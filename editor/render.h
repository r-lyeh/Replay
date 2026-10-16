// editor/render.h - drawing the world: render components and the node tree walk.
// Part of replay.c: included once, in order, from there (one compilation unit).

// ---------------------------------------------------------------------------
// Lua helpers (all take absolute stack indices)
// ---------------------------------------------------------------------------

static bool gizmo_wanted(Viewer *V, const char *path);   // (ui.h: under a selected node?)
static int absidx(lua_State *L, int i) {
  return (i > 0 || i <= LUA_REGISTRYINDEX) ? i : lua_gettop(L) + i + 1;
}

static double fnum(lua_State *L, int t, const char *k, double def) {
  lua_getfield(L, t, k);
  double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : def;
  lua_pop(L, 1);
  return v;
}

// which components a node has: one pass over its table (lua_next), not a lookup for each kind it might have (a
// forest's thousands of trees have two or three, and the walks ask for some twenty): the walks look up only those
enum {
  CM_HIDDEN, CM_LAYER, CM_TRANSFORM, CM_XFORM, CM_POS, CM_COLOR, CM_TRIS, CM_RECT, CM_CIRCLE, CM_TILEMAP, CM_LINES,
  CM_SPRITE, CM_IMAGE, CM_TEXT, CM_BULLETS, CM_PARTICLES, CM_CAMERA3D, CM_BOUNDS, CM_REF, CM_TRANSFORM3D, CM_XFORM3D,
  CM_PARTICLES3D, CM_BILLBOARD, CM_MESH, CM_FOLIAGE3D, CM_LANDSCAPE3D, CM_BOUNDS3D, CM_ANIMATOR, CM_N
};
static const char *CM_NAME[CM_N] = {
  "hidden", "layer", "transform", "xform", "pos", "color", "tris", "rect", "circle", "tilemap", "lines",
  "sprite", "image", "text", "bullets", "particles", "camera3d", "bounds", "ref", "transform3d", "xform3d",
  "particles3d", "billboard", "mesh", "foliage3d", "landscape3d", "bounds3d", "animator"
};
#define CM(b) (1ull << (b))
static Uint64 comp_mask(lua_State *L, int t) {
  static size_t len[CM_N];
  if (!len[0]) for (int i = 0; i < CM_N; i++) len[i] = SDL_strlen(CM_NAME[i]);
  Uint64 m = 0;
  comps_push_store(L, t);                          // (a node's components' proxy: its store, columns.h)
  t = lua_gettop(L);
  lua_pushnil(L);
  while (lua_next(L, t)) {
    if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) != LUA_TNIL) {
      size_t n; const char *k = lua_tolstring(L, -2, &n);
      for (int i = 0; i < CM_N; i++) if (len[i] == n && k[0] == CM_NAME[i][0] && !memcmp(k, CM_NAME[i], n)) { m |= CM(i); break; }
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
  return m;
}
// a node's components at stack `c` (its proxy, columns.h, or a plain table): replaced there by its store (read straight,
// not through the proxy's __index) -> which ones it has; kept in its NodeState while nothing is assigned to n.c
static Uint64 comp_mask_of(lua_State *L, int c) {
  c = lua_absindex(L, c);
  NodeState *ns = comps_state(L, c);
  comps_push_store(L, c); lua_replace(L, c);
  if (ns && ns->cm_ok && ns->cm_ver == ns->ver) return ns->cm;
  Uint64 m = comp_mask(L, c);
  if (ns) { ns->cm = m; ns->cm_ver = ns->ver; ns->cm_ok = 1; }
  return m;
}
static Mat mat_of_row(Row *tr) {                  // (a typed 2D transform's matrix: kept in its row till it's written)
  if (tr->cache_ver != tr->ver) {
    float x = (float)row_num(tr, TR2_X, 0), y = (float)row_num(tr, TR2_Y, 0), r = (float)row_num(tr, TR2_R, 0), s = (float)row_num(tr, TR2_S, 1);
    float sx = (float)row_num(tr, TR2_SX, s), sy = (float)row_num(tr, TR2_SY, s);
    float kx = (float)row_num(tr, TR2_SHEAR, 0), ky = (float)row_num(tr, TR2_SHEAR_Y, 0);   // (as draw_node's for a plain one)
    Mat Lm = { cosf(r) * sx, sinf(r) * sx, -sinf(r) * sy, cosf(r) * sy, x, y };
    if (kx != 0 || ky != 0) {
      Mat A = Lm;
      Lm.a = A.a + A.c * ky; Lm.b = A.b + A.d * ky;
      Lm.c = A.c - A.a * kx; Lm.d = A.d - A.b * kx;
    }
    SDL_memcpy(tr->cache, &Lm, sizeof Lm);
    tr->cache_ver = tr->ver;
  }
  Mat Lm;
  SDL_memcpy(&Lm, tr->cache, sizeof Lm);
  return Lm;
}
static bool fbool(lua_State *L, int t, const char *k) {
  lua_getfield(L, t, k);
  bool v = lua_toboolean(L, -1);
  lua_pop(L, 1);
  return v;
}

static double inum(lua_State *L, int t, int i, double def) {
  lua_rawgeti(L, t, i);
  double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : def;
  lua_pop(L, 1);
  return v;
}

// read a color table at index t: {r,g,b,a} or {r=,g=,b=,a=}
static Col color_of_row(const Row *r, Col def) {  // (a typed colour: the list first, then r g b a)
  Col c;
  c.r = (Uint8)row_num(r, 0, row_num(r, 4, def.r)); c.g = (Uint8)row_num(r, 1, row_num(r, 5, def.g));
  c.b = (Uint8)row_num(r, 2, row_num(r, 6, def.b)); c.a = (Uint8)row_num(r, 3, row_num(r, 7, 255));
  return c;
}
static Col read_color(lua_State *L, int t, Col def) {
  if (!lua_istable(L, t)) return def;
  Col c;
  Row *r = row_of(L, t);                           // (a typed one: its row, columns.h)
  if (r) return color_of_row(r, def);
  c.r = (Uint8)inum(L, t, 1, fnum(L, t, "r", def.r));
  c.g = (Uint8)inum(L, t, 2, fnum(L, t, "g", def.g));
  c.b = (Uint8)inum(L, t, 3, fnum(L, t, "b", def.b));
  c.a = (Uint8)inum(L, t, 4, fnum(L, t, "a", 255));
  return c;
}

static float g_alpha = 1.f;                        // everything drawn this much (a ghost: faint)

static void set_color(Viewer *V, Col c) {
  SDL_SetRenderDrawColor(V->ren, c.r, c.g, c.b, (Uint8)(c.a * g_alpha));
}

// call world:method(arg at index argi) -> leaves 1 result on the stack
static bool world_call(Viewer *V, const char *method, int argi, const char *sarg) {
  lua_State *L = V->L;
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_getfield(L, -1, method);
  lua_pushvalue(L, -2);
  if (sarg) lua_pushstring(L, sarg); else lua_pushvalue(L, argi);
  lua_remove(L, -4);                               // drop the world copy
  if (lua_pcall(L, 2, 1, 0) != 0) {
    SDL_snprintf(V->err, sizeof V->err, "%s", lua_tostring(L, -1));
    lua_pop(L, 1);
    lua_pushnil(L);
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// drawing the recognised components
// ---------------------------------------------------------------------------

#define MAXPTS 4096
static SDL_FPoint pts[MAXPTS];
static SDL_Vertex verts[MAXPTS * 3];

static SDL_FColor fcol(Col c) {
  SDL_FColor f = { c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f * g_alpha };
  return f;
}

static void draw_poly(Viewer *V, int n, bool fill, Col col) {
  if (n < 2) return;
  if (fill && n >= 3) {                            // fan from the first point
    int nv = 0;
    SDL_FColor fc = fcol(col);
    for (int i = 1; i + 1 < n && nv + 3 <= MAXPTS * 3; i++) {
      SDL_FPoint tri[3] = { pts[0], pts[i], pts[i + 1] };
      for (int k = 0; k < 3; k++) {
        verts[nv].position = tri[k]; verts[nv].color = fc;
        verts[nv].tex_coord.x = verts[nv].tex_coord.y = 0; nv++;
      }
    }
    SDL_RenderGeometry(V->ren, NULL, verts, nv, NULL, 0);
    acc_solid = true;
  } else {
    set_color(V, col);
    SDL_RenderLines(V->ren, pts, n);
    acc_stroke(pts, n);
  }
}

static void draw_lines(Viewer *V, int t, Mat M, Col col) {
  lua_State *L = V->L;
  int len = (int)objlen(L, t), n = 0;
  for (int i = 1; i + 1 <= len && n < MAXPTS - 1; i += 2)
    pts[n++] = xfa(M, (float)inum(L, t, i, 0), (float)inum(L, t, i + 1, 0));
  if (fbool(L, t, "loop") && n > 2) pts[n++] = pts[0];
  draw_poly(V, n, false, col);
}

static void draw_tris(Viewer *V, int t, Mat M, Col col) {
  lua_State *L = V->L;
  int len = (int)objlen(L, t), nv = 0;
  SDL_FColor fc = fcol(col);
  for (int i = 1; i + 5 <= len && nv + 3 <= MAXPTS * 3; i += 6) {
    for (int k = 0; k < 3; k++) {
      verts[nv].position = xfa(M, (float)inum(L, t, i + k * 2, 0), (float)inum(L, t, i + k * 2 + 1, 0));
      verts[nv].color = fc;
      verts[nv].tex_coord.x = verts[nv].tex_coord.y = 0;
      nv++;
    }
  }
  if (nv) SDL_RenderGeometry(V->ren, NULL, verts, nv, NULL, 0);
  acc_solid = true;
}

static void draw_rect_wh(Viewer *V, float w, float h, bool fill, Mat M, Col col) {
  w /= 2; h /= 2;
  pts[0] = xfa(M, -w, -h); pts[1] = xfa(M, w, -h);
  pts[2] = xfa(M, w, h);   pts[3] = xfa(M, -w, h); pts[4] = pts[0];
  draw_poly(V, fill ? 4 : 5, fill, col);
}
static void draw_rect_row(Viewer *V, Row *r, Mat M, Col col) {   // (a typed one: its row, columns.h)
  draw_rect_wh(V, (float)row_num(r, RECT_W, 10), (float)row_num(r, RECT_H, 10), row_num(r, RECT_FILL, 0) != 0, M, col);
}
static void draw_rect(Viewer *V, int t, Mat M, Col col) {
  Row *r = row_of(V->L, t);
  if (r) { draw_rect_row(V, r, M, col); return; }
  draw_rect_wh(V, (float)fnum(V->L, t, "w", 10), (float)fnum(V->L, t, "h", 10), fbool(V->L, t, "fill"), M, col);
}

static void draw_circle_rn(Viewer *V, float r, int n, bool fill, Mat M, Col col) {
  if (n < 3) n = 3;
  if (n > MAXPTS - 2) n = MAXPTS - 2;
  for (int i = 0; i <= n; i++) {
    float a = (float)i / n * 6.2831853f;
    pts[i] = xfa(M, r * cosf(a), r * sinf(a));
  }
  draw_poly(V, fill ? n : n + 1, fill, col);
}
static void draw_circle_row(Viewer *V, Row *cr, Mat M, Col col) {   // (a typed one: its row, columns.h)
  draw_circle_rn(V, (float)row_num(cr, CIRC_R, 10), (int)row_num(cr, CIRC_N, 24), row_num(cr, CIRC_FILL, 0) != 0, M, col);
}
static void draw_circle(Viewer *V, int t, Mat M, Col col) {
  Row *cr = row_of(V->L, t);
  if (cr) { draw_circle_row(V, cr, M, col); return; }
  draw_circle_rn(V, (float)fnum(V->L, t, "r", 10), (int)fnum(V->L, t, "n", 24), fbool(V->L, t, "fill"), M, col);
}

static bool ttf_draw(Viewer *V, int t, Mat M, Col col, const char *s);   // (below: text = { ..., font = "x.ttf" })
static void draw_text(Viewer *V, int t, Mat M, Col col) {
  lua_State *L = V->L;
  const char *s = NULL;
  if (lua_type(L, t) == LUA_TSTRING) s = lua_tostring(L, t);
  else if (lua_istable(L, t)) {
    lua_rawgeti(L, t, 1);
    s = lua_tostring(L, -1);
    lua_pop(L, 1);                 // string stays alive: it lives in the table
  }
  if (!s) return;
  if (lua_istable(L, t) && ttf_draw(V, t, M, col, s)) return;   // (a TrueType font: its own way)
  float k = 1;                                     // text = { "big", size = 4 }: scaled
  if (lua_istable(L, t)) {                         // font, also by the transform/zoom
    double size = fnum(L, t, "size", 0);
    if (size > 0) k = (float)(size * SDL_sqrt(M.a * M.a + M.b * M.b));
    if (k < 0.25f) k = 0.25f;
  }
  SDL_FPoint p = xfa(M, 0, 0);
  acc_add(p.x, p.y);
  acc_add(p.x + 8.f * k * (float)strlen(s), p.y + 8.f * k);  // debug font is 8x8
  acc_solid = true;
  set_color(V, col);
  if (k == 1) { SDL_RenderDebugText(V->ren, p.x, p.y, s); return; }
  SDL_Rect clip;                                   // (a clip rect scales too: a player's view, players.h)
  bool clipped = SDL_RenderClipEnabled(V->ren) && SDL_GetRenderClipRect(V->ren, &clip);
  float s0x = 1, s0y = 1;                          // (on top of the scale already set: retina)
  SDL_GetRenderScale(V->ren, &s0x, &s0y);
  SDL_SetRenderScale(V->ren, k * s0x, k * s0y);
  if (clipped) {
    SDL_Rect c = { (int)SDL_floorf(clip.x / k), (int)SDL_floorf(clip.y / k), (int)SDL_ceilf(clip.w / k), (int)SDL_ceilf(clip.h / k) };
    SDL_SetRenderClipRect(V->ren, &c);
  }
  SDL_RenderDebugText(V->ren, p.x / k, p.y / k, s);
  SDL_SetRenderScale(V->ren, s0x, s0y);
  if (clipped) SDL_SetRenderClipRect(V->ren, &clip);
}

// sprite = { "row", "row", ..., palette = { ["#"] = {r,g,b,a} }, px = 1 }
static void draw_sprite(Viewer *V, int t, Mat M, Col col) {
  lua_State *L = V->L;
  int rows = (int)objlen(L, t), nv = 0;
  float px = (float)fnum(L, t, "px", 1);
  lua_getfield(L, t, "palette");
  int pal = lua_gettop(L);
  int cols = 0;
  for (int y = 1; y <= rows; y++) {
    lua_rawgeti(L, t, y);
    size_t w = 0;
    lua_tolstring(L, -1, &w);
    if ((int)w > cols) cols = (int)w;
    lua_pop(L, 1);
  }
  float ox = -cols * px / 2, oy = -rows * px / 2;
  for (int y = 0; y < rows; y++) {
    lua_rawgeti(L, t, y + 1);
    size_t w = 0;
    const char *row = lua_tolstring(L, -1, &w);
    for (int x = 0; row && x < (int)w; x++) {
      char ch = row[x];
      if (ch == '.' || ch == ' ') continue;
      Col c = col;
      if (lua_istable(L, pal)) {
        char key[2] = { ch, 0 };
        lua_getfield(L, pal, key);
        c = read_color(L, lua_gettop(L), col);
        lua_pop(L, 1);
      }
      if (nv + 6 > MAXPTS * 3) break;
      float x0 = ox + x * px, y0 = oy + y * px;
      SDL_FPoint q[4] = { xfa(M, x0, y0), xfa(M, x0 + px, y0),
                          xfa(M, x0 + px, y0 + px), xfa(M, x0, y0 + px) };
      int idx[6] = { 0, 1, 2, 0, 2, 3 };
      SDL_FColor fc = fcol(c);
      for (int k = 0; k < 6; k++) {
        verts[nv].position = q[idx[k]]; verts[nv].color = fc;
        verts[nv].tex_coord.x = verts[nv].tex_coord.y = 0; nv++;
      }
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);                   // palette
  if (nv) SDL_RenderGeometry(V->ren, NULL, verts, nv, NULL, 0);
  acc_solid = true;
}

// image = "/assets/ship.png"  or  { "/assets/ship.png", w = 32, h = 32,
//          color = { r, g, b, a }, smooth = false, src = { x, y, w, h }, ax =, ay =,
//          outline1 = { r, g, b, a }, outline2 = { r, g, b, a } }
//          or { "/assets/ui.atlas.lua", frame = "ship" } (atlas_get, below)
// A picture from the game's assets/ folder (a folder world's; a script's: the
// common/ folder beside it, shared by the single-file games), centred on the node, w x h world units (default: its
// size in pixels), turning and scaling with the transform. `color` tints it
// (default: as it is; the node's colour doesn't). smooth = false: crisp
// pixels when scaled. Read again when its file changes on disk. outline1: a
// 1 px outline round its opaque pixels (the picture's pixels), outline2 one
// more px round that (runtime/anim.lua's frames carry them: a:image).
typedef struct { int x, y, w, h, r; SDL_Texture *t; } TexOutline;   // (an outline of a part of it, r px: tex_outline)
typedef struct { char file[1024]; SDL_Texture *tex; int w, h; SDL_Time mtime; Uint64 checked; bool smooth;
                 unsigned char *px; TexOutline ol[32]; int nol;
                 bool loading; unsigned load_gen; } Tex;   // (loading: read off the main thread (jobs.h); its old picture till then)
static Tex texs[256];
static int ntexs;

static SDL_Texture *g_dot_tex;                     // (bullets' soft dot: draw_bullets)
// placeholders while an asset is read off the main thread (/config placeholders, boot.lua viewer_placeholders; read
// once a frame): 0 none, 1 the kind's own (a model a grey box, a picture a checkerboard, a landscape a flat plane),
// 2 an asset of the game's (its name in file: read at once, not off the main thread)
static struct { int model, texture, landscape; char model_file[512], texture_file[512]; } g_ph;
static void placeholders_read(Viewer *V) {
  lua_State *L = V->L;
  SDL_zero(g_ph);
  if (V->world == LUA_NOREF) return;
  lua_getglobal(L, "viewer_placeholders");
  if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  if (lua_pcall(L, 1, 3, 0) != 0) { lua_pop(L, 1); return; }
  int *k[3] = { &g_ph.model, &g_ph.texture, &g_ph.landscape };
  char *f[3] = { g_ph.model_file, g_ph.texture_file, NULL };
  for (int i = 0; i < 3; i++) {
    int at = -3 + i;
    if (lua_type(L, at) == LUA_TSTRING && f[i]) { *k[i] = 2; SDL_strlcpy(f[i], lua_tostring(L, at), 512); }
    else *k[i] = lua_toboolean(L, at) ? 1 : 0;
  }
  lua_pop(L, 3);
}
static const unsigned char *ph_checker_px(void) {   // (64 x 64, 8 px squares, two greys: RGBA)
  static unsigned char px[64 * 64 * 4];
  static bool made;
  if (!made) {
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
      unsigned char v = ((x / 8 + y / 8) & 1) ? 200 : 120, *q = &px[(y * 64 + x) * 4];
      q[0] = q[1] = q[2] = v; q[3] = 255;
    }
    made = true;
  }
  return px;
}
static SDL_Texture *g_ph_checker;                  // (the 2D one, the renderer's; made again after a reset)
static SDL_Texture *ph_checker(Viewer *V) {
  if (!g_ph_checker) {
    g_ph_checker = SDL_CreateTexture(V->ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 64, 64);
    if (g_ph_checker) { SDL_UpdateTexture(g_ph_checker, NULL, ph_checker_px(), 64 * 4); SDL_SetTextureScaleMode(g_ph_checker, SDL_SCALEMODE_NEAREST); }
  }
  return g_ph_checker;
}
static void tex_reset(void) {                      // (the renderer lost its textures: read them again)
  if (g_dot_tex) { SDL_DestroyTexture(g_dot_tex); g_dot_tex = NULL; }
  if (g_ph_checker) { SDL_DestroyTexture(g_ph_checker); g_ph_checker = NULL; }
  for (int i = 0; i < ntexs; i++) {
    if (texs[i].tex) SDL_DestroyTexture(texs[i].tex);
    for (int k = 0; k < texs[i].nol; k++) if (texs[i].ol[k].t) SDL_DestroyTexture(texs[i].ol[k].t);
    SDL_free(texs[i].px);
  }
  ntexs = 0;
}

static char g_export_root[1024];                 // (export.h's: where runtime/ and plugins/ are)
// "plugin:tiles.png" (a tile map's tileset: plugins/tilemap's own) -> <root>plugins/tilemap/tiles.png
static void tex_file(Viewer *V, const char *name, char *out, size_t size) {
  if (!strncmp(name, "plugin:", 7)) { SDL_snprintf(out, size, "%splugins/tilemap/%s", g_export_root, name + 7); return; }
  char dir[1024];
  SDL_strlcpy(dir, V->path, sizeof dir);
  if (!V->isdir) {                                 // (a script: its folder)
    char *a = SDL_strrchr(dir, '/'), *b = SDL_strrchr(dir, '\\');
    char *e = a > b ? a : b;
    if (e) *e = 0;
  }
  if (!strncmp(name, "/assets/", 8)) name += 8;
  else if (name[0] == '/') name++;
  SDL_snprintf(out, size, "%s/%s/%s", dir, V->isdir ? "assets" : "common", name);   // (a script's: common/ beside it, shared)
}

// TrueType text (SDL3_ttf): text = { "Hello 🙂", font = "/assets/x.ttf" | "sans" |
// "sans-bold" | "mono", size = 24 (pixels), align = "left" | "center" | "right",
// width = 200 (wrapped to it, in the node's units; "\n" breaks a line too; the
// lines aligned in it), shear = 0.2 (slanted: its top leans right by that much
// of its height, a cursive; negative: left), fallback = "/assets/emoji.ttf"
// (glyphs the font lacks: emoji...), shadow = true (or its colour: a dark copy
// under it, to read over anything) }. Drawn from the node's place (its top
// left; centre / right: that edge there) with the node's whole transform:
// moved, turned, scaled, sheared (transform.shear) like any drawing; rendered at
// the size it shows (the scale and the zoom: sharp), a texture cached per
// text, font, size, width and colour. Built-in fonts: runtime/fonts/
// (Roboto, Roboto Mono: Apache 2.0). Colour emoji need a colour emoji font
// (Noto Color Emoji, Twemoji...) and a FreeType that reads it. No font, or
// it can't be read: the 8 x 8 font, as without `font`.
typedef struct { char file[1024], fb[1024]; int px; TTF_Font *f, *ff; Uint64 used; } TFont;
typedef struct { TFont *font; int px, wrap, align; Uint32 rgb; char *s; SDL_Texture *tex; int w, h; SDL_Renderer *ren; Uint64 used; } TText;
static TFont tfonts[16];
static TText ttexts[256];
static void ttf_text_free(TText *x) { if (x->tex) SDL_DestroyTexture(x->tex); SDL_free(x->s); SDL_zerop(x); }
static void ttf_reset(void) { for (int i = 0; i < (int)SDL_arraysize(ttexts); i++) if (ttexts[i].s) ttf_text_free(&ttexts[i]); }   // (the GPU lost its textures: made again)
static void font_file(Viewer *V, const char *name, char *out, size_t n) {
  if (!SDL_strcmp(name, "sans") || !SDL_strcmp(name, "sans-bold") || !SDL_strcmp(name, "mono")) {
    SDL_snprintf(out, n, "%sruntime/fonts/%s.ttf", g_export_root, name);
    return;
  }
  tex_file(V, name, out, n);
}
static TTF_Font *font_get(Viewer *V, const char *name, const char *fallback, int px, TFont **slot) {
  if (!TTF_WasInit()) return NULL;
  char file[1024], fb[1024] = { 0 };
  font_file(V, name, file, sizeof file);
  if (fallback) font_file(V, fallback, fb, sizeof fb);
  TFont *best = NULL, *old = &tfonts[0];
  for (int i = 0; i < (int)SDL_arraysize(tfonts); i++) {
    TFont *f = &tfonts[i];
    if (f->f && f->px == px && !SDL_strcmp(f->file, file) && !SDL_strcmp(f->fb, fb)) { best = f; break; }
    if (!f->f) { old = f; if (old->used == 0) break; }
    else if (f->used < old->used) old = f;
  }
  if (!best) {
    if (old->f) {                                  // (the least used: closed, its texts with it)
      for (int i = 0; i < (int)SDL_arraysize(ttexts); i++)
        if (ttexts[i].font == old && ttexts[i].s) ttf_text_free(&ttexts[i]);
      TTF_CloseFont(old->f);
      if (old->ff) TTF_CloseFont(old->ff);
    }
    SDL_zerop(old);
    old->f = TTF_OpenFont(file, (float)px);
    if (!old->f) return NULL;
    if (fb[0]) { old->ff = TTF_OpenFont(fb, (float)px); if (old->ff) TTF_AddFallbackFont(old->f, old->ff); }   // (kept open with it, closed with it)
    SDL_strlcpy(old->file, file, sizeof old->file);
    SDL_strlcpy(old->fb, fb, sizeof old->fb);
    old->px = px;
    best = old;
  }
  best->used = SDL_GetTicksNS();
  if (slot) *slot = best;
  return best->f;
}
// a text's texture (white on clear for the shadow: its colour then; else in its colour)
static TText *ttf_text(Viewer *V, TFont *tf, TTF_Font *f, int px, int wrap, int align, SDL_Color c, const char *s) {
  Uint32 rgb = ((Uint32)c.r << 16) | ((Uint32)c.g << 8) | c.b;
  TText *tt = NULL, *old = &ttexts[0];
  for (int i = 0; i < (int)SDL_arraysize(ttexts); i++) {
    TText *x = &ttexts[i];
    if (x->s && x->font == tf && x->px == px && x->wrap == wrap && x->align == align && x->rgb == rgb && x->ren == V->ren && !SDL_strcmp(x->s, s)) { tt = x; break; }
    if (!x->s) { old = x; if (old->used == 0) break; }
    else if (x->used < old->used) old = x;
  }
  if (!tt) {                                       // (made once, kept while it's drawn: a score changing makes a new one)
    if (old->s) ttf_text_free(old);
    TTF_SetFontWrapAlignment(f, align == 1 ? TTF_HORIZONTAL_ALIGN_CENTER : align == 2 ? TTF_HORIZONTAL_ALIGN_RIGHT : TTF_HORIZONTAL_ALIGN_LEFT);
    SDL_Surface *sf = TTF_RenderText_Blended_Wrapped(f, s, 0, (SDL_Color){ c.r, c.g, c.b, 255 }, wrap);
    if (!sf) return NULL;
    old->tex = SDL_CreateTextureFromSurface(V->ren, sf);
    old->w = sf->w; old->h = sf->h;
    SDL_DestroySurface(sf);
    if (!old->tex) return NULL;
    SDL_SetTextureBlendMode(old->tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(old->tex, SDL_SCALEMODE_LINEAR);
    old->font = tf; old->px = px; old->wrap = wrap; old->align = align; old->rgb = rgb; old->ren = V->ren; old->s = SDL_strdup(s);
    tt = old;
  }
  tt->used = SDL_GetTicksNS();
  return tt;
}
// its quad: in the node's units (the texture's pixels / k), from x0, its top leaning `shear`
static void ttf_quad(Viewer *V, Mat M, TText *tt, float k, float x0, float y0, float shear, Uint8 alpha, bool pick) {
  float w = tt->w / k, h = tt->h / k;
  SDL_FPoint q[4] = { xfa(M, x0 + shear * h, y0), xfa(M, x0 + w + shear * h, y0), xfa(M, x0 + w, y0 + h), xfa(M, x0, y0 + h) };
  if (M.b == 0 && M.c == 0) {                      // (not turned: on whole pixels, or a centred text half a pixel off is blurred,
    float sx = 1, sy = 1;                          //  as an odd width's half is: the texture's pixels on the screen's)
    SDL_GetRenderScale(V->ren, &sx, &sy);
    float dx = SDL_roundf(q[3].x * sx) / sx - q[3].x, dy = SDL_roundf(q[0].y * sy) / sy - q[0].y;
    for (int i = 0; i < 4; i++) { q[i].x += dx; q[i].y += dy; }
  }
  static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
  SDL_Vertex v[4];
  for (int i = 0; i < 4; i++) {
    v[i].position = q[i]; v[i].color = (SDL_FColor){ 1, 1, 1, alpha / 255.f };
    v[i].tex_coord.x = uv[i][0]; v[i].tex_coord.y = uv[i][1];
    if (pick) acc_add(q[i].x, q[i].y);
  }
  static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
  SDL_RenderGeometry(V->ren, tt->tex, v, 4, idx, 6);
}
static bool ttf_draw(Viewer *V, int t, Mat M, Col col, const char *s) {
  lua_State *L = V->L;
  lua_getfield(L, t, "font");
  const char *fname = lua_tostring(L, -1);
  lua_pop(L, 1);                                   // (it lives in the table)
  if (!fname) return false;
  lua_getfield(L, t, "fallback");
  const char *fb = lua_tostring(L, -1);
  lua_pop(L, 1);
  lua_getfield(L, t, "align");
  const char *align = lua_tostring(L, -1);
  lua_pop(L, 1);
  int al = align && !SDL_strcmp(align, "center") ? 1 : align && !SDL_strcmp(align, "right") ? 2 : 0;
  float scale = SDL_sqrtf(SDL_fabsf(M.a * M.d - M.b * M.c));   // (the area's scale: turned, sheared or not, the size it shows)
  if (scale <= 0) return true;
  int px = (int)SDL_roundf((float)fnum(L, t, "size", 16) * scale);
  if (px < 4) px = 4;
  if (px > 512) px = 512;
  float k = px / (float)fnum(L, t, "size", 16);    // (texture pixels per node unit)
  if (k <= 0) k = 1;
  float width = (float)fnum(L, t, "width", 0);
  int wrap = width > 0 ? (int)SDL_roundf(width * k) : 0;
  float shear = (float)fnum(L, t, "shear", 0);
  TFont *tf = NULL;
  TTF_Font *f = font_get(V, fname, fb, px, &tf);
  if (!f) return false;
  TText *tt = ttf_text(V, tf, f, px, wrap, al, (SDL_Color){ col.r, col.g, col.b, 255 }, s);
  if (!tt) return false;
  float w = tt->w / k;
  float box = wrap > 0 ? width : w;                // (wrapped: aligned in its width; else at the node)
  float x0 = al == 1 ? -box / 2 : al == 2 ? -box : 0;
  if (wrap > 0 && al == 1) x0 += (box - w) / 2;   // (a wrapped text narrower than its width: its lines centred / right in it)
  else if (wrap > 0 && al == 2) x0 += box - w;
  acc_solid = true;
  lua_getfield(L, t, "shadow");                    // (shadow = true: a dark copy under it, down right; or its colour { r, g, b [, a] })
  if (lua_toboolean(L, -1)) {
    int sc[4] = { 0, 0, 0, col.a * 3 / 4 };
    if (lua_istable(L, -1))
      for (int i = 0; i < 4; i++) { lua_rawgeti(L, -1, i + 1); if (lua_isnumber(L, -1)) sc[i] = (int)lua_tonumber(L, -1); lua_pop(L, 1); }
    TText *sh = ttf_text(V, tf, f, px, wrap, al, (SDL_Color){ (Uint8)SDL_clamp(sc[0], 0, 255), (Uint8)SDL_clamp(sc[1], 0, 255), (Uint8)SDL_clamp(sc[2], 0, 255), 255 }, s);
    float d = px / 14.f < 1 ? 1 : px / 14.f;
    if (sh) ttf_quad(V, M, sh, k, x0 + d / k, d / k, shear, (Uint8)SDL_clamp(sc[3], 0, 255), false);
  }
  lua_pop(L, 1);
  ttf_quad(V, M, tt, k, x0, 0, shear, col.a, true);
  return true;
}
// host_text_size(text, font, size [, width]) -> w, h (pixels at that size, wrapped to width px; nil: no such font). w:text_size.
static Viewer *g_font_viewer;
static int l_text_size(lua_State *L) {            // host_text_size(text, font, size [, width]) -> w, h (wrapped to width: the lines' box)
  const char *s = luaL_checkstring(L, 1), *fname = luaL_optstring(L, 2, "sans");
  int px = (int)luaL_optnumber(L, 3, 16);
  int wrap = (int)luaL_optnumber(L, 4, 0);
  if (!g_font_viewer || px < 1) return 0;
  TTF_Font *f = font_get(g_font_viewer, fname, NULL, px, NULL);
  if (!f) return 0;
  int w = 0, h = 0;
  if (!TTF_GetStringSizeWrapped(f, s, 0, wrap > 0 ? wrap : 0, &w, &h)) return 0;
  lua_pushinteger(L, w); lua_pushinteger(L, h);
  return 2;
}
static void fonts_register(lua_State *L, Viewer *V) { g_font_viewer = V; lua_register(L, "host_text_size", l_text_size); }

// pictures read off the main thread (jobs.h): the file read and decoded on a worker, its texture made on the main
// thread (the renderer's) when the job is done, if the slot still wants it; meanwhile its old picture, or none (a
// placeholder: /config placeholders.texture). Its pixels kept (outlines, 3D textures: no second read).
typedef struct { char file[1024]; unsigned gen; unsigned char *px; int w, h; Viewer *V; } TexLoad;
static unsigned tex_load_gens;
static bool g_tex_sync;                            // (set around a call that needs the picture now)
static void tex_load_run(Job *j, void *ctx) {      // (on a worker; or at once)
  (void)j;
  TexLoad *L = ctx;
  size_t len = 0;
  void *data = SDL_LoadFile(L->file, &len);
  if (!data) return;
  int w = 0, h = 0;
  unsigned char *px = editor_image_decode(data, (int)len, &w, &h);
  SDL_free(data);
  if (!px) return;
  L->px = SDL_malloc((size_t)w * h * 4);           // (ours: SDL_free'd with the slot; the decoder's freed its own way)
  if (L->px) { SDL_memcpy(L->px, px, (size_t)w * h * 4); L->w = w; L->h = h; }
  editor_image_free(px);
}
static void tex_load_put(Viewer *V, Tex *t, TexLoad *L) {   // (the picture into its slot: what was there goes)
  if (t->tex) { SDL_DestroyTexture(t->tex); t->tex = NULL; }
  for (int k = 0; k < t->nol; k++) if (t->ol[k].t) SDL_DestroyTexture(t->ol[k].t);
  t->nol = 0;
  SDL_free(t->px); t->px = NULL;
  t->loading = false;
  if (!L->px) return;
  t->tex = SDL_CreateTexture(V->ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, L->w, L->h);
  if (t->tex) {
    SDL_UpdateTexture(t->tex, NULL, L->px, L->w * 4);
    SDL_SetTextureBlendMode(t->tex, SDL_BLENDMODE_BLEND);
    if (!t->smooth) SDL_SetTextureScaleMode(t->tex, SDL_SCALEMODE_NEAREST);
    t->w = L->w; t->h = L->h;
    t->px = L->px; L->px = NULL;
  }
}
static void tex_load_done(Job *j, void *ctx, bool cancelled) {   // (on the main thread)
  (void)j;
  TexLoad *L = ctx;
  Tex *t = NULL;
  for (int i = 0; i < ntexs && !t; i++) if (texs[i].loading && texs[i].load_gen == L->gen && !strcmp(texs[i].file, L->file)) t = &texs[i];
  if (t && !cancelled) tex_load_put(L->V, t, L);
  else if (t) t->loading = false;
  SDL_free(L->px); SDL_free(L);
}
static void tex_load(Viewer *V, Tex *t) {
  if (g_tex_sync || !jobs_async()) {               // (now: a test's, REPLAY_JOBS=0)
    TexLoad L = { 0 };
    SDL_strlcpy(L.file, t->file, sizeof L.file);
    tex_load_run(NULL, &L);
    tex_load_put(V, t, &L);
    SDL_free(L.px);
    return;
  }
  TexLoad *L = SDL_calloc(1, sizeof(TexLoad));
  if (!L) return;
  SDL_strlcpy(L->file, t->file, sizeof L->file);
  L->V = V;
  L->gen = t->load_gen = ++tex_load_gens;
  t->loading = true;
  char jn[64];
  SDL_snprintf(jn, sizeof jn, "picture %s", SDL_strrchr(t->file, '/') ? SDL_strrchr(t->file, '/') + 1 : t->file);
  jobs_add(tex_load_run, tex_load_done, L, jn);
}

// its pixels (RGBA): read once, kept while it's the same file (outlines, 3D textures)
static bool tex_pixels(Tex *t) {
  if (t->px) return true;
  if (!t->tex) return false;
  size_t len = 0;
  void *data = SDL_LoadFile(t->file, &len);
  if (!data) return false;
  int iw = 0, ih = 0;
  unsigned char *px = editor_image_decode(data, (int)len, &iw, &ih);
  SDL_free(data);
  if (!px) return false;
  if (iw != t->w || ih != t->h) { editor_image_free(px); return false; }
  t->px = SDL_malloc((size_t)iw * ih * 4);
  if (t->px) SDL_memcpy(t->px, px, (size_t)iw * ih * 4);
  editor_image_free(px);
  return t->px != NULL;
}
// the outline of a part of a picture (x, y, w, h): (w + 2r) x (h + 2r), white
// where its pixel isn't solid (alpha under 128) but one within r px is (8
// ways): drawn with a colour, a solid outline, r px thick (its own pixels only:
// not its neighbours' in a sheet). Cached a part and r.
static SDL_Texture *tex_outline(Viewer *V, Tex *t, int x0, int y0, int w, int h, int r) {
  if (!t->tex || w <= 0 || h <= 0 || w > 4096 || h > 4096) return NULL;
  for (int k = 0; k < t->nol; k++) {
    TexOutline *o = &t->ol[k];
    if (o->x == x0 && o->y == y0 && o->w == w && o->h == h && o->r == r) return o->t;
  }
  if (!tex_pixels(t)) return NULL;
  int W = w + 2 * r, H = h + 2 * r;
  Uint32 *out = SDL_calloc((size_t)W * H, 4);
  if (!out) return NULL;
  #define SOLID(px_, py_) ((px_) >= 0 && (py_) >= 0 && (px_) < w && (py_) < h && x0 + (px_) >= 0 && y0 + (py_) >= 0 && x0 + (px_) < t->w && y0 + (py_) < t->h \
                           && t->px[((size_t)(y0 + (py_)) * t->w + x0 + (px_)) * 4 + 3] >= 128)
  for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) {
    int px = i - r, py = j - r;
    if (SOLID(px, py)) continue;
    bool on = false;
    for (int dy = -r; dy <= r && !on; dy++) for (int dx = -r; dx <= r && !on; dx++) if (SOLID(px + dx, py + dy)) on = true;
    if (on) out[(size_t)j * W + i] = 0xFFFFFFFFu;
  }
  #undef SOLID
  SDL_Texture *tx = SDL_CreateTexture(V->ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, W, H);
  if (tx) {
    SDL_UpdateTexture(tx, NULL, out, W * 4);
    SDL_SetTextureBlendMode(tx, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tx, SDL_SCALEMODE_NEAREST);
  }
  SDL_free(out);
  if (t->nol == (int)SDL_arraysize(t->ol)) {       // (full: start over)
    for (int k = 0; k < t->nol; k++) if (t->ol[k].t) SDL_DestroyTexture(t->ol[k].t);
    t->nol = 0;
  }
  t->ol[t->nol++] = (TexOutline){ x0, y0, w, h, r, tx };
  return tx;
}

static Tex *tex_get(Viewer *V, const char *name) {
  char file[1024];
  tex_file(V, name, file, sizeof file);
  Tex *t = NULL;
  for (int i = 0; i < ntexs && !t; i++) if (!strcmp(texs[i].file, file)) t = &texs[i];
  if (!t) {
    if (ntexs == (int)(sizeof texs / sizeof texs[0])) tex_reset();   // (full: start over)
    t = &texs[ntexs++];
    SDL_zerop(t);
    SDL_strlcpy(t->file, file, sizeof t->file);
    t->smooth = true;
  }
  Uint64 now = SDL_GetTicks();
  if (!t->checked || now - t->checked > 1000 || g_tex_sync) {   // its file changed (or appeared): read it again
    t->checked = now;
    SDL_PathInfo pi;
    SDL_Time m = SDL_GetPathInfo(file, &pi) ? pi.modify_time : 0;
    if (!t->loading && (m != t->mtime || (!t->tex && m))) { t->mtime = m; tex_load(V, t); }
  }
  return t;
}

// image = { "/assets/ui.atlas.lua", frame = "ship" }: a frame of an atlas
// (plugins/atlaspacker). Its file is plain data (read in a Lua state of its own,
// no libraries; again when it changes): { image = "/assets/ui.png", frames =
// { { path = "/assets/ship.png", x, y, w, h, deg }... } }. `frame` is a
// frame's name (a cut atlas's: `name = "man1"`), its path, or its path's end
// without the extension ("ship", "rocks/big"). deg = 90: kept turned a
// quarter clockwise in the sheet (w x h: its own size).
// at = "sheet": drawn where it is in the sheet, the sheet centred on the node
// (a Game & Watch screen: every segment's node at the same place, each one
// lit where it belongs); with `src` too.
typedef struct { char path[256], name[64]; float x, y, w, h; int deg; } AtlFrame;
typedef struct { char file[1024], image[512]; AtlFrame *f; int n; SDL_Time mtime; Uint64 checked; } Atl;
static Atl atls[32];
static int natls;

static Atl *atlas_get(Viewer *V, const char *name) {
  char file[1024];
  tex_file(V, name, file, sizeof file);
  Atl *a = NULL;
  for (int i = 0; i < natls && !a; i++) if (!strcmp(atls[i].file, file)) a = &atls[i];
  if (!a) {
    if (natls == (int)(sizeof atls / sizeof atls[0])) { for (int i = 0; i < natls; i++) SDL_free(atls[i].f); natls = 0; }
    a = &atls[natls++];
    SDL_zerop(a);
    SDL_strlcpy(a->file, file, sizeof a->file);
  }
  Uint64 now = SDL_GetTicks();
  if (a->checked && now - a->checked < 1000) return a;
  a->checked = now;
  SDL_PathInfo pi;
  SDL_Time m = SDL_GetPathInfo(file, &pi) ? pi.modify_time : 0;
  if (m == a->mtime && a->f) return a;
  a->mtime = m;
  SDL_free(a->f); a->f = NULL; a->n = 0; a->image[0] = 0;
  lua_State *L = luaL_newstate();                  // (no libraries: data only)
  if (L && luaL_loadfilex(L, file, "t") == LUA_OK && lua_pcall(L, 0, 1, 0) == LUA_OK && lua_istable(L, -1)) {
    lua_getfield(L, -1, "image");
    if (lua_type(L, -1) == LUA_TSTRING) SDL_strlcpy(a->image, lua_tostring(L, -1), sizeof a->image);
    lua_pop(L, 1);
    lua_getfield(L, -1, "frames");
    int n = lua_istable(L, -1) ? (int)objlen(L, -1) : 0;
    if (n > 0) a->f = SDL_calloc(n, sizeof *a->f);
    for (int i = 1; a->f && i <= n; i++) {
      lua_rawgeti(L, -1, i);
      if (lua_istable(L, -1)) {
        int ft = lua_gettop(L);
        AtlFrame *f = &a->f[a->n++];
        lua_getfield(L, ft, "path");
        if (lua_type(L, -1) == LUA_TSTRING) SDL_strlcpy(f->path, lua_tostring(L, -1), sizeof f->path);
        lua_pop(L, 1);
        lua_getfield(L, ft, "name");
        if (lua_type(L, -1) == LUA_TSTRING) SDL_strlcpy(f->name, lua_tostring(L, -1), sizeof f->name);
        lua_pop(L, 1);
        f->x = (float)fnum(L, ft, "x", 0); f->y = (float)fnum(L, ft, "y", 0);
        f->w = (float)fnum(L, ft, "w", 0); f->h = (float)fnum(L, ft, "h", 0);
        f->deg = (int)fnum(L, ft, "deg", 0);
      }
      lua_pop(L, 1);
    }
  }
  if (L) lua_close(L);
  return a;
}

static const AtlFrame *atlas_find(const Atl *a, const char *frame) {
  size_t fl = SDL_strlen(frame);
  for (int i = 0; i < a->n; i++) if (a->f[i].name[0] && !strcmp(a->f[i].name, frame)) return &a->f[i];
  for (int i = 0; i < a->n; i++) if (!strcmp(a->f[i].path, frame)) return &a->f[i];
  for (int i = 0; i < a->n; i++) {                 // ("ship": ".../ship.png")
    const char *p = a->f[i].path, *dot = SDL_strrchr(p, '.'), *sl = SDL_strrchr(p, '/');
    size_t pl = dot && (!sl || dot > sl) ? (size_t)(dot - p) : SDL_strlen(p);
    if (pl >= fl && !strncmp(p + pl - fl, frame, fl) && (pl == fl || p[pl - fl - 1] == '/')) return &a->f[i];
  }
  return NULL;
}

// an image's settings, read once (from its Lua value, or its row: a typed one, columns.h), then drawn (draw_image_p)
typedef struct {
  const char *name, *frame, *at;
  bool tab;                                        // (a table: its settings; a string: the file alone)
  bool src, srcl[4], srcn[4]; float srcv[4], srcnv[4];   // (src = { x, y, w, h }: its list, then its names)
  bool has_w, has_h, has_ax, has_ay; float w, h, ax, ay;
  bool has_color; Col color;
  int smooth;                                      // (-1: not said: smooth)
  bool has_ol[2]; Col ol[2];                       // (outline2, outline1)
} ImgP;
static bool img_from_lua(lua_State *L, int t, ImgP *p) {   // (draws nothing: the strings stay alive in t while it's drawn)
  SDL_zerop(p); p->smooth = -1;
  if (lua_type(L, t) == LUA_TSTRING) { p->name = lua_tostring(L, t); return p->name != NULL; }
  if (!lua_istable(L, t)) return false;
  p->tab = true;
  lua_rawgeti(L, t, 1); p->name = lua_tostring(L, -1); lua_pop(L, 1);
  if (!p->name) return false;
  lua_getfield(L, t, "frame"); p->frame = lua_tostring(L, -1); lua_pop(L, 1);
  lua_getfield(L, t, "src");
  if (lua_istable(L, -1)) {
    int sidx = lua_gettop(L);
    static const char *SN[4] = { "x", "y", "w", "h" };
    p->src = true;
    for (int k = 0; k < 4; k++) {
      lua_rawgeti(L, sidx, k + 1); if (lua_isnumber(L, -1)) { p->srcl[k] = true; p->srcv[k] = (float)lua_tonumber(L, -1); } lua_pop(L, 1);
      lua_getfield(L, sidx, SN[k]); if (lua_isnumber(L, -1)) { p->srcn[k] = true; p->srcnv[k] = (float)lua_tonumber(L, -1); } lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  lua_getfield(L, t, "w"); if (lua_isnumber(L, -1)) { p->has_w = true; p->w = (float)lua_tonumber(L, -1); } lua_pop(L, 1);
  lua_getfield(L, t, "h"); if (lua_isnumber(L, -1)) { p->has_h = true; p->h = (float)lua_tonumber(L, -1); } lua_pop(L, 1);
  lua_getfield(L, t, "at"); p->at = lua_tostring(L, -1); lua_pop(L, 1);
  lua_getfield(L, t, "ax"); if (lua_isnumber(L, -1)) { p->has_ax = true; p->ax = (float)lua_tonumber(L, -1); } lua_pop(L, 1);
  lua_getfield(L, t, "ay"); if (lua_isnumber(L, -1)) { p->has_ay = true; p->ay = (float)lua_tonumber(L, -1); } lua_pop(L, 1);
  lua_getfield(L, t, "color"); if (lua_istable(L, -1)) { p->has_color = true; p->color = read_color(L, lua_gettop(L), (Col){ 255, 255, 255, 255 }); } lua_pop(L, 1);
  lua_getfield(L, t, "smooth"); if (!lua_isnil(L, -1)) p->smooth = lua_toboolean(L, -1); lua_pop(L, 1);
  for (int k = 0; k < 2; k++) {
    lua_getfield(L, t, k == 0 ? "outline2" : "outline1");
    if (lua_istable(L, -1)) { p->has_ol[k] = true; p->ol[k] = read_color(L, lua_gettop(L), (Col){ 0, 0, 0, 255 }); }
    lua_pop(L, 1);
  }
  return true;
}
static bool img_from_row(Row *r, ImgP *p) {        // (a typed image: its row's fields, the same)
  SDL_zerop(p); p->smooth = -1; p->tab = true;
  p->name = row_str(r, IMG_FILE);
  if (!p->name) return false;
  p->frame = row_str(r, IMG_FRAME); p->at = row_str(r, IMG_AT);
  Row *sr = row_kid(r, IMG_SRC);
  if (sr) {
    p->src = true;
    for (int k = 0; k < 4; k++) {
      if (row_has(sr, k)) { p->srcl[k] = true; p->srcv[k] = (float)row_num(sr, k, 0); }
      if (row_has(sr, 4 + k)) { p->srcn[k] = true; p->srcnv[k] = (float)row_num(sr, 4 + k, 0); }
    }
  }
  if (row_has(r, IMG_W)) { p->has_w = true; p->w = (float)row_num(r, IMG_W, 0); }
  if (row_has(r, IMG_H)) { p->has_h = true; p->h = (float)row_num(r, IMG_H, 0); }
  if (row_has(r, IMG_AX)) { p->has_ax = true; p->ax = (float)row_num(r, IMG_AX, 0); }
  if (row_has(r, IMG_AY)) { p->has_ay = true; p->ay = (float)row_num(r, IMG_AY, 0); }
  Row *cr = row_kid(r, IMG_COLOR);
  if (cr) { p->has_color = true; p->color = color_of_row(cr, (Col){ 255, 255, 255, 255 }); }
  if (row_has(r, IMG_SMOOTH)) p->smooth = row_num(r, IMG_SMOOTH, 1) != 0;
  for (int k = 0; k < 2; k++) {
    Row *orow = row_kid(r, k == 0 ? IMG_OUTLINE2 : IMG_OUTLINE1);
    if (orow) { p->has_ol[k] = true; p->ol[k] = color_of_row(orow, (Col){ 0, 0, 0, 255 }); }
  }
  return true;
}
static void draw_image_p(Viewer *V, const ImgP *p, Mat M);
static void draw_image(Viewer *V, int t, Mat M, Col col) {
  (void)col;
  ImgP p;
  Row *r = row_of(V->L, t);
  if (r && r->raw) r = NULL;                       // (something of its own kept raw: read through Lua, as a plain one)
  if (r ? img_from_row(r, &p) : img_from_lua(V->L, t, &p)) draw_image_p(V, &p, M);
}
static void draw_image_p(Viewer *V, const ImgP *p, Mat M) {
  const char *name = p->name;
  bool tab = p->tab;
  const AtlFrame *fr = NULL;                       // a frame of an atlas
  char sheet[512];
  if (tab) {
    const char *fname = p->frame;
    size_t nl = SDL_strlen(name);
    if (fname && nl > 4 && !SDL_strcasecmp(name + nl - 4, ".lua")) {
      Atl *a = atlas_get(V, name);
      fr = a && a->image[0] ? atlas_find(a, fname) : NULL;
      if (fr) { SDL_strlcpy(sheet, a->image, sizeof sheet); name = sheet; }
    }
  }
  Tex *tx = tex_get(V, name);
  float sx = 0, sy = 0, sw = tx->tex ? (float)tx->w : 16, sh = tx->tex ? (float)tx->h : 16;   // src: a part of the picture, px
  bool part = false;
  if (fr) { sx = fr->x; sy = fr->y; sw = fr->w; sh = fr->h; part = true; }
  if (tab && !fr && p->src) {                       // src = { x, y, w, h } (an atlas's frame: plugins/atlaspacker)
    float *sv[4] = { &sx, &sy, &sw, &sh };
    for (int k = 0; k < 4; k++) if (p->srcl[k]) *sv[k] = p->srcv[k];
    for (int k = 0; k < 4; k++) if (p->srcn[k]) *sv[k] = p->srcnv[k];
    part = true;
  }
  float w = p->has_w ? p->w : sw;
  float h = p->has_h ? p->h : sh;
  float ox = 0, oy = 0;                            // at = "sheet": where the part is in the whole picture, centred on the node
  bool turned0 = fr && ((fr->deg % 360 + 360) % 360) == 90;
  if (tab && part && tx->tex) {
    const char *at = p->at;
    if (at && !strcmp(at, "sheet")) {
      float ow = turned0 ? sh : sw, oh = turned0 ? sw : sh;   // (what it takes in the sheet)
      ox = sx + ow / 2 - tx->w / 2.f; oy = sy + oh / 2 - tx->h / 2.f;
    }
  }
  // ax, ay: the point of the picture (its part's pixels) on the node; default its middle (runtime/anim.lua's anchor)
  if (p->has_ax && sw > 0) ox += w / 2 - p->ax * (w / sw);
  if (p->has_ay && sh > 0) oy += h / 2 - p->ay * (h / sh);
  SDL_FPoint q[4] = { xfa(M, ox - w / 2, oy - h / 2), xfa(M, ox + w / 2, oy - h / 2), xfa(M, ox + w / 2, oy + h / 2), xfa(M, ox - w / 2, oy + h / 2) };
  if (!tx->tex && tx->loading) {                   // being read (jobs.h): its placeholder (/config placeholders.texture), or nothing
    Tex *ph = g_ph.texture == 2 ? (g_tex_sync = true, tex_get(V, g_ph.texture_file)) : NULL;
    g_tex_sync = false;
    SDL_Texture *pt = g_ph.texture == 1 ? ph_checker(V) : ph && ph->tex ? ph->tex : NULL;
    if (pt) {
      SDL_Vertex v4[4];
      static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
      for (int i = 0; i < 4; i++) { v4[i].position = q[i]; v4[i].color = (SDL_FColor){ 1, 1, 1, g_alpha }; v4[i].tex_coord = (SDL_FPoint){ uv[i][0], uv[i][1] }; acc_add(q[i].x, q[i].y); }
      static const int idx6[6] = { 0, 1, 2, 0, 2, 3 };
      SDL_RenderGeometry(V->ren, pt, v4, 4, idx6, 6);
    }
    return;
  }
  if (!tx->tex) {                                  // not there (or not an image): a magenta box where it would be
    for (int i = 0; i < 4; i++) pts[i] = q[i];
    pts[4] = q[0];
    draw_poly(V, 5, false, (Col){ 255, 0, 255, 255 });
    return;
  }
  Col tint = p->has_color ? p->color : (Col){ 255, 255, 255, 255 };
  bool smooth = p->smooth != 0;
  if (smooth != tx->smooth) {
    SDL_SetTextureScaleMode(tx->tex, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    tx->smooth = smooth;
  }
  SDL_FColor fc = fcol(tint);
  float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
  bool turned = fr && ((fr->deg % 360 + 360) % 360) == 90;   // (kept turned: it takes sh x sw there)
  if (part && tx->w > 0 && tx->h > 0) { u0 = sx / tx->w; v0 = sy / tx->h; u1 = (sx + (turned ? sh : sw)) / tx->w; v1 = (sy + (turned ? sw : sh)) / tx->h; }
  float uv[4][2] = { { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 } };
  if (turned) {                                    // its top left is the sheet's top right, and so on round
    float r[4][2] = { { u1, v0 }, { u1, v1 }, { u0, v1 }, { u0, v0 } };
    SDL_memcpy(uv, r, sizeof uv);
  }
  SDL_Vertex v[4];
  for (int i = 0; i < 4; i++) {
    v[i].position = q[i]; v[i].color = fc;
    v[i].tex_coord.x = uv[i][0]; v[i].tex_coord.y = uv[i][1];
    acc_add(q[i].x, q[i].y);
  }
  static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
  if (tab && !turned) {                            // outline2 (2 px round it), then outline1 over its inner px: baked, solid (tex_outline)
    for (int k = 0; k < 2; k++) {
      if (!p->has_ol[k]) continue;
      Col oc = p->ol[k];
      int r = k == 0 ? 2 : 1;
      int px0 = (int)SDL_floorf(sx), py0 = (int)SDL_floorf(sy), pw0 = (int)SDL_ceilf(sw), ph0 = (int)SDL_ceilf(sh);
      SDL_Texture *ot = tex_outline(V, tx, px0, py0, pw0, ph0, r);
      if (!ot) continue;
      float pw = sw > 0 ? w / sw : 1, ph = sh > 0 ? h / sh : 1;   // (one of its pixels, in world units)
      float ex = r * pw, ey = r * ph;
      SDL_FPoint qq[4] = { xfa(M, ox - w / 2 - ex, oy - h / 2 - ey), xfa(M, ox + w / 2 + ex, oy - h / 2 - ey),
                           xfa(M, ox + w / 2 + ex, oy + h / 2 + ey), xfa(M, ox - w / 2 - ex, oy + h / 2 + ey) };
      SDL_FColor c = fcol(oc);
      c.a *= fc.a;                                 // (a faded picture: its outline too)
      static const float ouv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
      SDL_Vertex ov[4];
      for (int i = 0; i < 4; i++) { ov[i].position = qq[i]; ov[i].color = c; ov[i].tex_coord.x = ouv[i][0]; ov[i].tex_coord.y = ouv[i][1]; }
      SDL_RenderGeometry(V->ren, ot, ov, 4, idx, 6);
    }
  }
  SDL_RenderGeometry(V->ren, tx->tex, v, 4, idx, 6);
  acc_solid = true;
}

// bullets = { "/assets/spark.png", size = 10, xy = { x1, y1, x2, y2, ... },
//   s = { size1, ... }, rgb = { 0xRRGGBB, ... }, a = { angle1, ... }, o = { 0..1, ... }, color = {...} }:
// many small pictures in one batch (a bullet-hell's bullets: runtime/bullets.lua).
// No picture: soft round dots. s / rgb / a are optional, one a bullet (size,
// tint, turn in radians, opacity); color tints them all. Not pickable one by one.
static SDL_Texture *dot_texture(Viewer *V) {       // a white disc with a soft edge, 32 x 32
  if (g_dot_tex) return g_dot_tex;
  Uint32 px[32 * 32];
  for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
    float dx = x + 0.5f - 16, dy = y + 0.5f - 16, d = SDL_sqrtf(dx * dx + dy * dy);
    float a = d < 13 ? 1.f : d < 16 ? (16 - d) / 3.f : 0.f;
    px[y * 32 + x] = ((Uint32)(a * 255) << 24) | 0xFFFFFF;
  }
  g_dot_tex = SDL_CreateTexture(V->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 32, 32);
  if (g_dot_tex) { SDL_UpdateTexture(g_dot_tex, NULL, px, 32 * 4); SDL_SetTextureBlendMode(g_dot_tex, SDL_BLENDMODE_BLEND); }
  return g_dot_tex;
}
// particles = { "fire.pfx", seed =, rate = ... } (plugins/particles' effects, runtime/particles.lua): the emitter where the
// node is, its particles in the world (they stay where they were made: a moving emitter leaves a trail); soft discs
// (or squares), blended as the effect says (alpha or add). Stepped with the frame's time while playing (g_fx_dt).
static float g_fx_dt;                              // (replay.c: this frame's seconds while playing, else 0)
static unsigned g_fx_frame;                        // (replay.c: +1 a frame: an emitter steps once a frame, however many views draw it)
static Mat g_cam2d = { 1, 0, 0, 1, 0, 0 };         // (draw_layers: the world to the screen)
static SDL_Texture *fx_tex(Viewer *V, bool square) {   // a soft disc (or a square), white: the particles' picture
  static SDL_Texture *t[2];
  if (t[square]) return t[square];
  enum { N = 32 };
  unsigned char px[N * N * 4];
  for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
    float dx = (x + 0.5f) / N * 2 - 1, dy = (y + 0.5f) / N * 2 - 1, r = sqrtf(dx * dx + dy * dy);
    float a = square ? 1 : SDL_clamp(1 - r, 0, 1);
    a = a * a * (3 - 2 * a);                       // (soft at its edge)
    unsigned char *p = &px[(y * N + x) * 4];
    p[0] = p[1] = p[2] = 255; p[3] = (unsigned char)(255 * a);
  }
  t[square] = SDL_CreateTexture(V->ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, N, N);
  if (t[square]) { SDL_UpdateTexture(t[square], NULL, px, N * 4); SDL_SetTextureScaleMode(t[square], SDL_SCALEMODE_LINEAR); }
  return t[square];
}
// viewer_particles' result at arr: a table, 9 numbers a particle -> how many; v9 the i-th's (fx_get)
static int fx_count(lua_State *L, int arr, const float **f) {
  *f = NULL;
  return lua_istable(L, arr) ? (int)objlen(L, arr) / 9 : 0;
}
static void fx_get(lua_State *L, int arr, const float *f, int i, float v[9]) {
  if (f) { SDL_memcpy(v, f + i * 9, sizeof(float) * 9); return; }
  for (int q = 0; q < 9; q++) { lua_rawgeti(L, arr, i * 9 + q + 1); v[q] = (float)lua_tonumber(L, -1); lua_pop(L, 1); }
}
static void draw_particles(Viewer *V, int t, Mat M, Col col) {
  lua_State *L = V->L;
  Mat C = g_cam2d;
  float det = C.a * C.d - C.b * C.c;
  if (fabsf(det) < 1e-12f) return;
  float X = M.tx - C.tx, Y = M.ty - C.ty;           // (the node's place on screen, back to the world)
  float wx = (C.d * X - C.c * Y) / det, wy = (-C.b * X + C.a * Y) / det, k = sqrtf(fabsf(det));
  int top = lua_gettop(L);
  lua_getglobal(L, "viewer_particles");
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_pushvalue(L, t);
  lua_pushnumber(L, g_fx_dt); lua_pushboolean(L, 0); lua_pushnumber(L, wx); lua_pushnumber(L, wy); lua_pushnumber(L, 0); lua_pushinteger(L, g_fx_frame);
  if (lua_pcall(L, 8, 3, 0) != 0 || lua_isnil(L, -3)) { lua_settop(L, top); return; }
  bool add = lua_isstring(L, -2) && !strcmp(lua_tostring(L, -2), "add"), square = lua_toboolean(L, -1);
  const float *ff;
  int arr = top + 1, n = fx_count(L, arr, &ff);
  if (n <= 0) { lua_settop(L, top); return; }
  SDL_Vertex *vx = SDL_malloc(sizeof *vx * 4 * (size_t)n);
  int *ix = SDL_malloc(sizeof *ix * 6 * (size_t)n);
  if (!vx || !ix) { SDL_free(vx); SDL_free(ix); lua_settop(L, top); return; }
  for (int i = 0; i < n; i++) {
    float v[9];
    fx_get(L, arr, ff, i, v);
    SDL_FPoint c = xf(C, v[0], v[1]);
    float h = v[3] * k / 2, rr = v[8] * 3.14159265f / 180, cs = cosf(rr) * h, sn = sinf(rr) * h;
    SDL_FColor fc = { v[4] / 255.f * col.r / 255.f, v[5] / 255.f * col.g / 255.f, v[6] / 255.f * col.b / 255.f, v[7] / 255.f * col.a / 255.f };
    static const float U[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } }, O[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    for (int q = 0; q < 4; q++) {
      SDL_Vertex *e = &vx[i * 4 + q];
      e->position = (SDL_FPoint){ c.x + O[q][0] * cs - O[q][1] * sn, c.y + O[q][0] * sn + O[q][1] * cs };
      e->color = fc; e->tex_coord = (SDL_FPoint){ U[q][0], U[q][1] };
    }
    int b = i * 4, *o = &ix[i * 6];
    o[0] = b; o[1] = b + 1; o[2] = b + 2; o[3] = b; o[4] = b + 2; o[5] = b + 3;
  }
  SDL_Texture *tx = fx_tex(V, square);
  if (tx) { SDL_SetTextureBlendMode(tx, add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND); SDL_RenderGeometry(V->ren, tx, vx, 4 * n, ix, 6 * n); }
  SDL_free(vx); SDL_free(ix);
  lua_settop(L, top);
}
static void draw_bullets(Viewer *V, int t, Mat M, Col col) {
  lua_State *L = V->L;
  if (!lua_istable(L, t)) return;
  lua_rawgeti(L, t, 1);
  const char *name = lua_tostring(L, -1);
  lua_pop(L, 1);
  SDL_Texture *tex = NULL;
  if (name) { Tex *tx = tex_get(V, name); tex = tx->tex; }
  if (!tex) tex = dot_texture(V);
  if (!tex) return;
  float size = (float)fnum(L, t, "size", 8);
  float k = SDL_sqrtf(SDL_fabsf(M.a * M.d - M.b * M.c));   // (the node's and the camera's scale)
  lua_getfield(L, t, "color");
  Col tint = read_color(L, lua_gettop(L), col);
  lua_pop(L, 1);
  lua_getfield(L, t, "xy"); int xy = lua_gettop(L);
  lua_getfield(L, t, "s"); int ss = lua_istable(L, -1) ? lua_gettop(L) : 0;
  lua_getfield(L, t, "rgb"); int rgb = lua_istable(L, -1) ? lua_gettop(L) : 0;
  lua_getfield(L, t, "a"); int an = lua_istable(L, -1) ? lua_gettop(L) : 0;
  lua_getfield(L, t, "o"); int op = lua_istable(L, -1) ? lua_gettop(L) : 0;
  int n = lua_istable(L, xy) ? (int)objlen(L, xy) / 2 : 0;
  enum { CHUNK = 512 };                             // (drawn in batches of 512)
  static SDL_Vertex v[CHUNK * 4];
  static int idx[CHUNK * 6];
  static bool idx_made;
  if (!idx_made) {
    for (int i = 0; i < CHUNK; i++) {
      int b = i * 4;
      idx[i * 6] = b; idx[i * 6 + 1] = b + 1; idx[i * 6 + 2] = b + 2;
      idx[i * 6 + 3] = b; idx[i * 6 + 4] = b + 2; idx[i * 6 + 5] = b + 3;
    }
    idx_made = true;
  }
  int m = 0;
  float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
  for (int i = 0; i < n; i++) {
    lua_rawgeti(L, xy, i * 2 + 1); lua_rawgeti(L, xy, i * 2 + 2);
    float x = (float)lua_tonumber(L, -2), y = (float)lua_tonumber(L, -1);
    lua_pop(L, 2);
    float sz = size, ang = 0;
    Col c = tint;
    if (ss) { lua_rawgeti(L, ss, i + 1); if (lua_isnumber(L, -1)) sz = (float)lua_tonumber(L, -1); lua_pop(L, 1); }
    if (an) { lua_rawgeti(L, an, i + 1); if (lua_isnumber(L, -1)) ang = (float)lua_tonumber(L, -1); lua_pop(L, 1); }
    if (op) {
      lua_rawgeti(L, op, i + 1);
      if (lua_isnumber(L, -1)) { float o = (float)lua_tonumber(L, -1); c.a = (Uint8)(c.a * (o < 0 ? 0 : o > 1 ? 1 : o)); }
      lua_pop(L, 1);
    }
    if (rgb) {
      lua_rawgeti(L, rgb, i + 1);
      if (lua_isnumber(L, -1)) {
        Uint32 h = (Uint32)lua_tonumber(L, -1);
        c.r = (Uint8)((((h >> 16) & 255) * tint.r) / 255); c.g = (Uint8)((((h >> 8) & 255) * tint.g) / 255); c.b = (Uint8)(((h & 255) * tint.b) / 255);
      }
      lua_pop(L, 1);
    }
    SDL_FPoint p = xf(M, x, y);
    float hs = sz * k / 2, ca = SDL_cosf(ang) * hs, sa = SDL_sinf(ang) * hs;
    SDL_FColor fc = fcol(c);
    SDL_FPoint q[4] = { { p.x - ca + sa, p.y - sa - ca }, { p.x + ca + sa, p.y + sa - ca },
                        { p.x + ca - sa, p.y + sa + ca }, { p.x - ca - sa, p.y - sa + ca } };
    static const float UV[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int j = 0; j < 4; j++) {
      SDL_Vertex *vv = &v[m * 4 + j];
      vv->position = q[j]; vv->color = fc; vv->tex_coord.x = UV[j][0]; vv->tex_coord.y = UV[j][1];
    }
    if (p.x < x0) x0 = p.x;
    if (p.y < y0) y0 = p.y;
    if (p.x > x1) x1 = p.x;
    if (p.y > y1) y1 = p.y;
    if (++m == CHUNK) { SDL_RenderGeometry(V->ren, tex, v, m * 4, idx, m * 6); m = 0; }
  }
  if (m) SDL_RenderGeometry(V->ren, tex, v, m * 4, idx, m * 6);
  lua_settop(L, xy - 1);
  (void)x0; (void)y0; (void)x1; (void)y1;          // (not pickable: a bullet isn't something to select)
}

// tilemap = { "/assets/level.tmap", layer = "ground", size = 16, color = {...} }:
// a layer of a tile map (plugins/tilemap: its .tmap file, plain data read in a
// Lua state of its own, again when it changes: edit the map, the game shows
// it). layer: its name or its index (default: the first). Drawn from the
// node's origin, a cell `size` world units (default: the tile's px), its
// tileset beside the .tmap ("tiles.png" -> assets/<the map's folder>/tiles.png),
// or the tilemap plugin's ("plugin:tiles.png": plugins/tilemap/tiles.png, exported with the game).
// layer = "*": every layer, in z order. A decals layer (kind = "decals"):
// its pictures placed freely (a tile of the tileset, or an image beside the
// map; x, y their middle, turned deg, scale, flip).
typedef struct { int tile; char image[256]; float x, y, deg, scale; bool flip; } TmDecal;
typedef struct { char name[64]; Uint16 *cells; float z; TmDecal *d; int nd; } TmLayer;
typedef struct { char file[1024], tileset[512]; int tile, w, h, n; TmLayer *l; SDL_Time mtime; Uint64 checked; } Tmap;
static Tmap tmaps[16];
static int ntmaps;

static void tmap_free(Tmap *m) {
  for (int i = 0; i < m->n; i++) { SDL_free(m->l[i].cells); SDL_free(m->l[i].d); }
  SDL_free(m->l); m->l = NULL; m->n = 0;
}
static Tmap *tmap_get(Viewer *V, const char *name) {
  char file[1024];
  tex_file(V, name, file, sizeof file);
  Tmap *m = NULL;
  for (int i = 0; i < ntmaps && !m; i++) if (!strcmp(tmaps[i].file, file)) m = &tmaps[i];
  if (!m) {
    if (ntmaps == (int)(sizeof tmaps / sizeof tmaps[0])) { for (int i = 0; i < ntmaps; i++) tmap_free(&tmaps[i]); ntmaps = 0; }
    m = &tmaps[ntmaps++];
    SDL_zerop(m);
    SDL_strlcpy(m->file, file, sizeof m->file);
  }
  Uint64 now = SDL_GetTicks();
  if (m->checked && now - m->checked < 1000) return m;
  m->checked = now;
  SDL_PathInfo pi;
  SDL_Time mt = SDL_GetPathInfo(file, &pi) ? pi.modify_time : 0;
  if (mt == m->mtime && m->l) return m;
  m->mtime = mt;
  tmap_free(m);
  m->tileset[0] = 0;
  lua_State *L = luaL_newstate();                  // (no libraries: data only)
  if (L && luaL_loadfilex(L, file, "t") == LUA_OK && lua_pcall(L, 0, 1, 0) == LUA_OK && lua_istable(L, -1)) {
    int t = lua_gettop(L);
    m->tile = (int)fnum(L, t, "tile", 16); m->w = (int)fnum(L, t, "w", 0); m->h = (int)fnum(L, t, "h", 0);
    int dg = (int)fnum(L, t, "digits", 2) == 4 ? 4 : 2;   // (hex digits a cell: 4 for a tileset of more than 256 tiles)
    if (m->tile < 1) m->tile = 16;
    lua_getfield(L, t, "tileset");
    const char *ts = lua_tostring(L, -1);
    if (ts && !strncmp(ts, "plugin:", 7)) SDL_strlcpy(m->tileset, ts, sizeof m->tileset);   // (the tilemap plugin's own: tex_file finds it)
    else if (ts) {                                 // beside the map: its folder under assets/
      char dir[512];
      SDL_strlcpy(dir, name, sizeof dir);
      char *sl = SDL_strrchr(dir, '/');
      if (sl) sl[1] = 0; else dir[0] = 0;
      SDL_snprintf(m->tileset, sizeof m->tileset, "%s%s", dir, ts);
    }
    lua_pop(L, 1);
    lua_getfield(L, t, "layers");
    int nl = lua_istable(L, -1) ? (int)objlen(L, -1) : 0;
    if (nl > 0 && m->w > 0 && m->h > 0 && m->w <= 4096 && m->h <= 4096) m->l = SDL_calloc(nl, sizeof *m->l);
    for (int i = 1; m->l && i <= nl; i++) {
      lua_rawgeti(L, -1, i);
      if (lua_istable(L, -1)) {
        int lt = lua_gettop(L);
        TmLayer *ly = &m->l[m->n++];
        lua_getfield(L, lt, "name");
        if (lua_type(L, -1) == LUA_TSTRING) SDL_strlcpy(ly->name, lua_tostring(L, -1), sizeof ly->name);
        lua_pop(L, 1);
        ly->z = (float)fnum(L, lt, "z", i);
        lua_getfield(L, lt, "decals");             // (a decals layer: its pictures)
        int nd = lua_istable(L, -1) ? (int)objlen(L, -1) : 0;
        if (nd > 0 && nd <= 65536) ly->d = SDL_calloc(nd, sizeof *ly->d);
        for (int k = 1; ly->d && k <= nd; k++) {
          lua_rawgeti(L, -1, k);
          if (lua_istable(L, -1)) {
            int dt = lua_gettop(L);
            TmDecal *dc = &ly->d[ly->nd++];
            dc->tile = (int)fnum(L, dt, "tile", 0);
            dc->x = (float)fnum(L, dt, "x", 0); dc->y = (float)fnum(L, dt, "y", 0);
            dc->deg = (float)fnum(L, dt, "deg", 0); dc->scale = (float)fnum(L, dt, "scale", 1);
            lua_getfield(L, dt, "flip"); dc->flip = lua_toboolean(L, -1); lua_pop(L, 1);
            lua_getfield(L, dt, "image");
            if (lua_type(L, -1) == LUA_TSTRING) {    // (beside the map, as its tileset)
              char dir[256];
              SDL_strlcpy(dir, name, sizeof dir);
              char *sl = SDL_strrchr(dir, '/');
              if (sl) sl[1] = 0; else dir[0] = 0;
              SDL_snprintf(dc->image, sizeof dc->image, "%s%s", dir, lua_tostring(L, -1));
            }
            lua_pop(L, 1);
          }
          lua_pop(L, 1);
        }
        lua_pop(L, 1);
        ly->cells = SDL_malloc(sizeof(Uint16) * m->w * m->h);
        for (int k = 0; k < m->w * m->h; k++) ly->cells[k] = 0xFFFF;
        lua_getfield(L, lt, "rows");
        for (int y = 0; lua_istable(L, -1) && y < m->h; y++) {
          lua_rawgeti(L, -1, y + 1);
          size_t len = 0;
          const char *row = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &len) : "";
          for (int x = 0; x < m->w && (size_t)(x * dg + dg - 1) < len; x++) {
            char hx[5] = { 0 };
            bool ok = true;
            for (int k = 0; k < dg; k++) { hx[k] = row[x * dg + k]; if (!SDL_isxdigit(hx[k])) ok = false; }
            if (ok) { long v = SDL_strtol(hx, NULL, 16); if (v >= 0 && v < 0xFFFF) ly->cells[y * m->w + x] = (Uint16)v; }
          }
          lua_pop(L, 1);
        }
        lua_pop(L, 1);
      }
      lua_pop(L, 1);
    }
  }
  if (L) lua_close(L);
  return m;
}

// the cells of a tile map (w x h, 0xFFFF: none) drawn from a tileset
static void draw_cells(Viewer *V, Mat M, const Uint16 *cells, int w, int h, int tile, float cs, Col tint, const char *tileset) {
  Tex *tx = tileset && tileset[0] ? tex_get(V, tileset) : NULL;
  if (!tx || !tx->tex) {                           // (no tileset: its outline in magenta)
    SDL_FPoint q[4] = { xfa(M, 0, 0), xfa(M, w * cs, 0), xfa(M, w * cs, h * cs), xfa(M, 0, h * cs) };
    for (int i = 0; i < 4; i++) pts[i] = q[i];
    pts[4] = q[0];
    draw_poly(V, 5, false, (Col){ 255, 0, 255, 255 });
    return;
  }
  if (tx->smooth) { SDL_SetTextureScaleMode(tx->tex, SDL_SCALEMODE_NEAREST); tx->smooth = false; }   // (pixel art: crisp)
  int cols = tx->w / tile;
  if (cols < 1) return;
  static SDL_Vertex *vb; static int *ib; static int cap;
  int nq = 0;
  for (int k = 0; k < w * h; k++) if (cells[k] != 0xFFFF) nq++;
  if (nq == 0) return;
  if (nq > cap) { cap = nq + 256; vb = SDL_realloc(vb, sizeof *vb * cap * 4); ib = SDL_realloc(ib, sizeof *ib * cap * 6); }
  SDL_FColor fc = fcol(tint);
  float iw = 1.f / tx->w, ih = 1.f / tx->h;
  int q = 0;
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    Uint16 c = cells[y * w + x];
    if (c == 0xFFFF) continue;
    float u0 = (c % cols) * tile * iw, v0 = (c / cols) * tile * ih, u1 = u0 + tile * iw, v1 = v0 + tile * ih;
    SDL_FPoint p[4] = { xfa(M, x * cs, y * cs), xfa(M, (x + 1) * cs, y * cs), xfa(M, (x + 1) * cs, (y + 1) * cs), xfa(M, x * cs, (y + 1) * cs) };
    float uv[4][2] = { { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 } };
    for (int i = 0; i < 4; i++) { vb[q * 4 + i].position = p[i]; vb[q * 4 + i].color = fc; vb[q * 4 + i].tex_coord.x = uv[i][0]; vb[q * 4 + i].tex_coord.y = uv[i][1]; }
    static const int I[6] = { 0, 1, 2, 0, 2, 3 };
    for (int i = 0; i < 6; i++) ib[q * 6 + i] = q * 4 + I[i];
    q++;
  }
  SDL_RenderGeometry(V->ren, tx->tex, vb, q * 4, ib, q * 6);
  acc_add(xfa(M, 0, 0).x, xfa(M, 0, 0).y);         // (picking: the map's whole rectangle)
  acc_add(xfa(M, w * cs, h * cs).x, xfa(M, w * cs, h * cs).y);
  acc_solid = true;
}

// tilemap = { rows = { "0001..", ... }, tileset = "plugin:tiles.png", tile = 16, size = 16 }:
// a layer given in place (a game that makes its maps as it plays: the
// dungeon / terrain generators' data), its rows as a .tmap writes them
static void draw_tilemap_rows(Viewer *V, int t, Mat M) {
  lua_State *L = V->L;
  lua_getfield(L, t, "rows");
  int r = lua_gettop(L);
  int h = (int)objlen(L, r), w = 0;
  int dg = (int)fnum(L, t, "digits", 2) == 4 ? 4 : 2;
  if (h > 0) { size_t n0 = 0; lua_rawgeti(L, r, 1); lua_tolstring(L, -1, &n0); w = (int)(n0 / dg); lua_pop(L, 1); }
  if (w <= 0 || h <= 0 || w > 1024 || h > 1024) { lua_settop(L, r - 1); return; }
  static Uint16 *cells; static int ccap;
  if (w * h > ccap) { ccap = w * h; cells = SDL_realloc(cells, sizeof *cells * ccap); }
  for (int y = 0; y < h; y++) {
    lua_rawgeti(L, r, y + 1);
    size_t n = 0;
    const char *row = lua_tolstring(L, -1, &n);
    for (int x = 0; x < w; x++) {
      Uint16 v = 0xFFFF;
      if (row && (size_t)(x * dg + dg - 1) < n && row[x * dg] != '.') {
        char hx[5] = { 0 };
        for (int k = 0; k < dg; k++) hx[k] = row[x * dg + k];
        long lv = SDL_strtol(hx, NULL, 16);
        if (lv >= 0 && lv < 0xFFFF) v = (Uint16)lv;
      }
      cells[y * w + x] = v;
    }
    lua_pop(L, 1);
  }
  lua_settop(L, r - 1);
  int tile = (int)fnum(L, t, "tile", 16);
  if (tile < 1) tile = 16;
  float cs = (float)fnum(L, t, "size", tile);
  Col tint = { 255, 255, 255, 255 };
  lua_getfield(L, t, "color"); tint = read_color(L, lua_gettop(L), tint); lua_pop(L, 1);
  lua_getfield(L, t, "tileset");
  char ts[512];
  SDL_strlcpy(ts, lua_isstring(L, -1) ? lua_tostring(L, -1) : "plugin:tiles.png", sizeof ts);
  lua_pop(L, 1);
  draw_cells(V, M, cells, w, h, tile, cs, tint, ts);
}

// a decals layer: each picture turned about its middle (x, y: map px, a cell `tile` px; cs: a cell's world units)
static void draw_decals(Viewer *V, Mat M, const TmLayer *ly, int tile, float cs, Col tint, const char *tileset) {
  float k = cs / tile;                             // (map px -> world units)
  Tex *ts = tileset && tileset[0] ? tex_get(V, tileset) : NULL;
  SDL_FColor fc = fcol(tint);
  static const int I[6] = { 0, 1, 2, 0, 2, 3 };
  for (int i = 0; i < ly->nd; i++) {
    const TmDecal *d = &ly->d[i];
    Tex *tx = d->image[0] ? tex_get(V, d->image) : ts;
    if (!tx || !tx->tex) continue;
    if (tx->smooth) { SDL_SetTextureScaleMode(tx->tex, SDL_SCALEMODE_NEAREST); tx->smooth = false; }
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1, w = (float)tx->w, h = (float)tx->h;
    if (!d->image[0]) {                            // a tile of the tileset
      int cols = tx->w / tile;
      if (cols < 1) continue;
      u0 = (float)(d->tile % cols) * tile / tx->w; v0 = (float)(d->tile / cols) * tile / tx->h;
      u1 = u0 + (float)tile / tx->w; v1 = v0 + (float)tile / tx->h;
      w = h = (float)tile;
    }
    if (d->flip) { float u = u0; u0 = u1; u1 = u; }
    float hw = w * d->scale / 2 * k, hh = h * d->scale / 2 * k;
    float a = d->deg * (float)SDL_PI_D / 180.f, c = SDL_cosf(a), sn = SDL_sinf(a);
    float lx[4] = { -hw, hw, hw, -hw }, lyy[4] = { -hh, -hh, hh, hh };
    float uv[4][2] = { { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 } };
    SDL_Vertex v[4];
    for (int j = 0; j < 4; j++) {
      float px = d->x * k + lx[j] * c - lyy[j] * sn, py = d->y * k + lx[j] * sn + lyy[j] * c;
      v[j].position = xfa(M, px, py); v[j].color = fc;
      v[j].tex_coord.x = uv[j][0]; v[j].tex_coord.y = uv[j][1];
      acc_add(v[j].position.x, v[j].position.y);
    }
    SDL_RenderGeometry(V->ren, tx->tex, v, 4, I, 6);
    acc_solid = true;
  }
}
static void draw_layer(Viewer *V, Mat M, Tmap *m, int li, float cs, Col tint) {
  if (m->l[li].nd > 0) draw_decals(V, M, &m->l[li], m->tile, cs, tint, m->tileset);
  else draw_cells(V, M, m->l[li].cells, m->w, m->h, m->tile, cs, tint, m->tileset);
}

static void draw_tilemap(Viewer *V, int t, Mat M, Col col) {
  lua_State *L = V->L;
  (void)col;
  if (lua_istable(L, t)) {                         // (rows in place: no file)
    lua_getfield(L, t, "rows");
    bool inl = lua_istable(L, -1);
    lua_pop(L, 1);
    if (inl) { draw_tilemap_rows(V, t, M); return; }
  }
  const char *name = NULL;
  if (lua_type(L, t) == LUA_TSTRING) name = lua_tostring(L, t);
  else if (lua_istable(L, t)) { lua_rawgeti(L, t, 1); name = lua_tostring(L, -1); lua_pop(L, 1); }
  if (!name) return;
  Tmap *m = tmap_get(V, name);
  if (!m->l || m->n == 0) return;
  int li = 0;                                      // which layer: its name, or its index ("*": all, by z)
  bool all = false;
  if (lua_istable(L, t)) {
    lua_getfield(L, t, "layer");
    if (lua_type(L, -1) == LUA_TNUMBER) li = (int)lua_tointeger(L, -1) - 1;
    else if (lua_type(L, -1) == LUA_TSTRING && !strcmp(lua_tostring(L, -1), "*")) all = true;
    else if (lua_type(L, -1) == LUA_TSTRING) { li = -1; for (int i = 0; i < m->n; i++) if (!strcmp(m->l[i].name, lua_tostring(L, -1))) li = i; }
    lua_pop(L, 1);
  }
  if (!all && (li < 0 || li >= m->n)) return;
  float cs = lua_istable(L, t) ? (float)fnum(L, t, "size", m->tile) : (float)m->tile;
  Col tint = { 255, 255, 255, 255 };
  if (lua_istable(L, t)) { lua_getfield(L, t, "color"); tint = read_color(L, lua_gettop(L), tint); lua_pop(L, 1); }
  if (!all) { draw_layer(V, M, m, li, cs, tint); return; }
  int ord[64], n = m->n < 64 ? m->n : 64;          // (by z, then place: insertion sort, stable)
  for (int i = 0; i < n; i++) {
    int j = i;
    while (j > 0 && m->l[ord[j - 1]].z > m->l[i].z) { ord[j] = ord[j - 1]; j--; }
    ord[j] = i;
  }
  for (int i = 0; i < n; i++) draw_layer(V, M, m, ord[i], cs, tint);
}

// camera3d = { w = 320, h = 180, eye = { 0, 2, 6 }, at = { 0, 0, 0 }, up = { 0, 1, 0 }, fov = 60,
//   near = 0.1, far = 100, clear = { r, g, b [, a] }, ambient = { r, g, b }, sun = { dir = { x, y, z },
//   color = { r, g, b } }, res = 1 }: a 3D viewport (docs/3D.md). The 3D nodes under it are drawn
// into a picture w x h (times res: its pixels a world unit), centred on the node, a part of the 2D
// world. A 3D node: transform3d = { x, y, z, rx, ry, rz, s | sx, sy, sz } (meters, radians; children
// follow), mesh = { "cube" | "plane" | "sphere" | "/assets/ship.glb", color = { r, g, b, a },
// texture = "/assets/crate.png" (in place of its own), hidden }. Drawn by the CPU (raster3d.h)
// until the GPU path comes (docs/3D.md, phase 3).
#include "mesh3d.h"
#include "raster3d.h"
#include "render3d.h"
typedef struct Cam3D_ {
  char path[256]; R3Target t; SDL_Texture *tex; int tw, th; Uint64 used; G3View g; bool gpu;   // gpu: drawn by render3d.h
  struct Pick3D_ *p3; int np3, cap3; float pvp[16], pw2, ph2; Mat pM;   // what a ray can hit (pick3d), as last drawn: the picture's size, place
  SDL_FRect rect;                                  // where its picture was drawn (picking's coordinates: the fly camera's)
  float geye[3], gat[3];                           // the game's camera, as last drawn
  bool fly; float feye[3], yaw, pitch; Uint64 fly_t;   // the editor's fly camera over it (not the game's: RMB held + WASD)
  bool read;                                       // (its GPU picture read back since drawn: host_camera3d reads it once)
  struct RetList_ *ret;                            // (its subtree's draw list, kept: retain3d.h)
  R3Target mask; SDL_Texture *otex; unsigned char *orgba; int ow, oh;   // the selected 3D nodes' outline (yellow, 2 px)
} Cam3D;
// the editor's fly camera (replay.c: RMB held on a camera3d's picture): mouse looks, W A S D Q E move
// (Shift: faster, the wheel: its speed), R gives the game's camera back. Never the game's state.
static struct { bool held; int cam; unsigned keys; float speed; } fly3d = { false, -1, 0, 3 };
static Viewer *g_mesh3d_viewer;                    // (host_mesh3d: the viewer the models are read for)
static Cam3D cams3d[8];
// the outline of the items marked (G3Item.outline): their silhouette (the CPU's, any path) grown 2 px, yellow,
// over the picture: cam->otex (pw x ph, clear elsewhere). -> false: none marked
static bool outline3d_build(Cam3D *cam, SDL_Renderer *ren, const G3View *G, const float vp[16], int pw, int ph) {
  bool any = false;
  for (int i = 0; i < G->n; i++) if (G->items[i].outline) any = true;
  if (!any) return false;
  static const unsigned char clear[4] = { 0, 0, 0, 0 };
  if (!r3_begin(&cam->mask, pw, ph, clear)) return false;
  R3Light L0;
  SDL_zero(L0);
  L0.ambient[0] = L0.ambient[1] = L0.ambient[2] = 1;
  static const float white[4] = { 1, 1, 1, 1 };
  for (int i = 0; i < G->n; i++) {
    const G3Item *it = &G->items[i];
    if (!it->outline) continue;
    pose3d_cpu((Mesh3D *)it->m);                   // (skinned on the GPU: posed here too, for its silhouette)
    r3_draw(&cam->mask, it->m, it->model, vp, white, &L0, it->has_cpu_tex ? &it->cpu_tex : NULL);
  }
  if (cam->ow != pw || cam->oh != ph || !cam->orgba) {
    SDL_free(cam->orgba);
    cam->orgba = SDL_malloc((size_t)pw * ph * 4);
    if (cam->otex) SDL_DestroyTexture(cam->otex);
    cam->otex = NULL;
    cam->ow = pw; cam->oh = ph;
    if (!cam->orgba) { cam->ow = cam->oh = 0; return false; }
  }
  SDL_memset(cam->orgba, 0, (size_t)pw * ph * 4);
  const unsigned char *m = cam->mask.rgba;
  int x0 = pw, y0 = ph, x1 = -1, y1 = -1;          // (the silhouette's box: only round it)
  for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) if (m[((size_t)y * pw + x) * 4 + 3]) {
    if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
  }
  if (x1 < 0) return false;
  const int R = 2;
  for (int y = SDL_max(0, y0 - R); y <= SDL_min(ph - 1, y1 + R); y++)
    for (int x = SDL_max(0, x0 - R); x <= SDL_min(pw - 1, x1 + R); x++) {
      if (m[((size_t)y * pw + x) * 4 + 3]) continue;
      bool close_by = false;  // (not "near": a macro in windows.h)
      for (int dy = -R; dy <= R && !close_by; dy++) for (int dx = -R; dx <= R && !close_by; dx++) {
        int xx = x + dx, yy = y + dy;
        if (dx * dx + dy * dy > R * R + 1 || xx < 0 || yy < 0 || xx >= pw || yy >= ph) continue;
        if (m[((size_t)yy * pw + xx) * 4 + 3]) close_by = true;
      }
      if (close_by) { unsigned char *o = &cam->orgba[((size_t)y * pw + x) * 4]; o[0] = 255; o[1] = 255; o[2] = 0; o[3] = 255; }
    }
  if (!cam->otex) {
    cam->otex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, pw, ph);
    if (!cam->otex) return false;
    SDL_SetTextureBlendMode(cam->otex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(cam->otex, SDL_SCALEMODE_NEAREST);
  }
  SDL_UpdateTexture(cam->otex, NULL, cam->orgba, pw * 4);
  return true;
}
static void outline3d_free(Cam3D *c) { if (c->otex) SDL_DestroyTexture(c->otex); SDL_free(c->orgba); SDL_free(c->mask.rgba); SDL_free(c->mask.depth); c->otex = NULL; c->orgba = NULL; c->mask.rgba = NULL; c->mask.depth = NULL; c->mask.w = c->mask.h = 0; c->ow = c->oh = 0; }
// the fly camera (replay.c calls these while RMB is held over a camera3d's picture)
static bool fly3d_begin(float x, float y) {        // x, y: picking's coordinates -> over a camera's picture?
  for (int i = 0; i < (int)SDL_arraysize(cams3d); i++) {
    const SDL_FRect *r = &cams3d[i].rect;
    if (cams3d[i].path[0] && x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h) {
      fly3d.held = true; fly3d.cam = i; fly3d.keys = 0;
      cams3d[i].fly_t = SDL_GetTicksNS();
      return true;
    }
  }
  return false;
}
static void fly3d_take(Cam3D *c) {                 // (first look or move: from the game's camera)
  if (c->fly) return;
  float d[3] = { c->gat[0] - c->geye[0], c->gat[1] - c->geye[1], c->gat[2] - c->geye[2] };
  v3_norm(d);
  SDL_memcpy(c->feye, c->geye, sizeof c->feye);
  c->yaw = atan2f(d[0], -d[2]); c->pitch = asinf(SDL_clamp(d[1], -1, 1));
  c->fly = true;
}
static void fly3d_look(float dx, float dy) {
  if (!fly3d.held || fly3d.cam < 0) return;
  Cam3D *c = &cams3d[fly3d.cam];
  fly3d_take(c);
  c->yaw += dx * 0.005f;
  c->pitch = SDL_clamp(c->pitch - dy * 0.005f, -1.55f, 1.55f);
}
static bool fly3d_key(SDL_Keycode k, bool down) {   // -> taken
  if (k == SDLK_C) k = SDLK_Q;                     // (C: down, as Q: a hand's reach from WASD on other layouts)
  static const SDL_Keycode keys[] = { SDLK_W, SDLK_S, SDLK_A, SDLK_D, SDLK_E, SDLK_Q, SDLK_LSHIFT, SDLK_RSHIFT };
  if (k == SDLK_R) { if (down && fly3d.cam >= 0) cams3d[fly3d.cam].fly = false; return true; }   // (R: the game's camera again)
  for (int i = 0; i < (int)SDL_arraysize(keys); i++) if (keys[i] == k) {
    unsigned bit = 1u << (i < 6 ? i : 6);
    if (down) fly3d.keys |= bit; else fly3d.keys &= ~bit;
    return true;
  }
  return false;
}
static void fly3d_end(void) { fly3d.held = false; fly3d.keys = 0; }
static void fly3d_apply(Cam3D *c, int idx, float eye[3], float at[3], float up[3]) {   // (draw_camera3d: its eye, at, up while flown)
  Uint64 now = SDL_GetTicksNS();
  float dt = SDL_min((now - c->fly_t) / 1e9f, 0.1f);
  c->fly_t = now;
  if (fly3d.held && fly3d.cam == idx && (fly3d.keys & 63)) {
    fly3d_take(c);
    float cp = cosf(c->pitch), f[3] = { cp * sinf(c->yaw), sinf(c->pitch), -cp * cosf(c->yaw) }, r[3] = { cosf(c->yaw), 0, sinf(c->yaw) };
    float v = fly3d.speed * ((fly3d.keys & 64) ? 4.f : 1.f) * dt;
    unsigned k = fly3d.keys;
    for (int a = 0; a < 3; a++) c->feye[a] += v * (f[a] * (((k & 1) ? 1 : 0) - ((k & 2) ? 1 : 0)) + r[a] * (((k & 8) ? 1 : 0) - ((k & 4) ? 1 : 0)));
    c->feye[1] += v * (((k & 16) ? 1 : 0) - ((k & 32) ? 1 : 0));
  }
  if (!c->fly) return;
  float cp = cosf(c->pitch);
  SDL_memcpy(eye, c->feye, 12);
  at[0] = eye[0] + cp * sinf(c->yaw); at[1] = eye[1] + sinf(c->pitch); at[2] = eye[2] - cp * cosf(c->yaw);
  up[0] = 0; up[1] = 1; up[2] = 0;
}
static void lite3d_release(void);
static void cams3d_release(void) { for (int i = 0; i < (int)SDL_arraysize(cams3d); i++) if (cams3d[i].g.col || cams3d[i].g.items) g3_view_free(&cams3d[i].g); lite3d_release(); }
static void v3_read(lua_State *L, int t, const char *k, float out[3], float d0, float d1, float d2) {
  out[0] = d0; out[1] = d1; out[2] = d2;
  lua_getfield(L, t, k);
  if (lua_istable(L, -1)) for (int i = 0; i < 3; i++) { lua_rawgeti(L, -1, i + 1); if (lua_isnumber(L, -1)) out[i] = (float)lua_tonumber(L, -1); lua_pop(L, 1); }
  lua_pop(L, 1);
}
static void rgb_read(lua_State *L, int t, const char *k, float out[4], float d0, float d1, float d2) {   // 0..255 -> 0..1
  Col c = { (Uint8)(d0 * 255), (Uint8)(d1 * 255), (Uint8)(d2 * 255), 255 };
  lua_getfield(L, t, k);
  c = read_color(L, lua_gettop(L), c);
  lua_pop(L, 1);
  out[0] = c.r / 255.f; out[1] = c.g / 255.f; out[2] = c.b / 255.f; out[3] = c.a / 255.f;
}
static int g_r3_nodes;                             // (3D nodes drawn this frame: V->drawn counts them too)
static bool gpu3d;                                 // (the viewport being walked is the GPU's)
// picking 3D nodes (picking.h pick3d_hook): while a camera3d is drawn, what can be hit is listed with it (its
// shape: a bounds3d component's box or sphere, else its mesh); a click sends a ray through the picture: the
// shapes are tested, and a mesh's box, then (hit) its triangles. The nearest wins.
typedef struct Pick3D_ { char path[256]; const Mesh3D *m; float model[16]; int shape; float c[3], s[3]; } Pick3D;   // shape: 0 the mesh, 1 a box (s: half sizes), 2 a sphere (s[0]: radius); c: its middle, the node's own space
static struct { bool on; struct Cam3D_ *cam; Mat M; float w, h, vp[16]; } pick3d;
static void pick3d_list(void *camp, const char *path, const Mesh3D *m, const float model[16], int shape, const float c[3], const float sz[3]) {
  Cam3D *cam = camp;
  if (cam->np3 == cam->cap3) {
    int cap = cam->cap3 ? cam->cap3 * 2 : 32;
    if (cap > 4096) return;
    Pick3D *p = SDL_realloc(cam->p3, sizeof *p * (size_t)cap);
    if (!p) return;
    cam->p3 = p; cam->cap3 = cap;
  }
  Pick3D *e = &cam->p3[cam->np3++];
  SDL_strlcpy(e->path, path, sizeof e->path);
  e->m = m; SDL_memcpy(e->model, model, sizeof e->model); e->shape = shape;
  SDL_memcpy(e->c, c, sizeof e->c); SDL_memcpy(e->s, sz, sizeof e->s);
}
static Uint64 g_cm = ~0ull;                        // (the node being drawn: its components, comp_mask's: a look-up only for what it has)
static bool g_3d_has2d, g_3d_walked;              // (a 3D view's walk met a node with something 2D: the 2D walk goes through its subtree too;
                                                   //  walked: it went through its subtree this frame)
#define CM_2D (CM(CM_LAYER) | CM(CM_TRANSFORM) | CM(CM_XFORM) | CM(CM_POS) | CM(CM_TRIS) | CM(CM_RECT) | CM(CM_CIRCLE) | CM(CM_TILEMAP) | \
               CM(CM_LINES) | CM(CM_SPRITE) | CM(CM_IMAGE) | CM(CM_TEXT) | CM(CM_BULLETS) | CM(CM_PARTICLES) | CM(CM_CAMERA3D) | CM(CM_BOUNDS) | CM(CM_REF))
static void pick3d_record(lua_State *L, int node, int comp, const Mesh3D *m, const float model[16], bool shape_only) {
  if (!pick3d.on || !pick3d.cam) return;
  bool has_b = (g_cm & CM(CM_BOUNDS3D)) != 0;
  if (shape_only && !has_b) return;                // (no bounds3d: nothing to record for its shape)
  Cam3D *pc = (Cam3D *)pick3d.cam;
  if (pc->np3 >= 4096) return;                     // (the list is full: pick3d_list keeps no more)
  lua_getfield(L, node, "path");
  const char *path = lua_tostring(L, -1);
  if (has_b) lua_getfield(L, comp, "bounds3d"); else lua_pushnil(L);                // bounds3d = { w, h, d } (a box) | { r } (a sphere), x, y, z: its middle
  float c[3] = { 0, 0, 0 }, sz[3] = { 0, 0, 0 };
  int shape = -1;
  if (lua_istable(L, -1)) {
    int b = lua_gettop(L);
    c[0] = (float)fnum(L, b, "x", 0); c[1] = (float)fnum(L, b, "y", 0); c[2] = (float)fnum(L, b, "z", 0);
    if (lua_getfield(L, b, "r"), lua_isnumber(L, -1)) { shape = 2; sz[0] = (float)lua_tonumber(L, -1); }
    lua_pop(L, 1);
    if (shape < 0) { shape = 1; sz[0] = (float)fnum(L, b, "w", 1) / 2; sz[1] = (float)fnum(L, b, "h", 1) / 2; sz[2] = (float)fnum(L, b, "d", 1) / 2; }
  }
  lua_pop(L, 1);
  if (path) {
    if (shape > 0 && shape_only) pick3d_list(pick3d.cam, path, NULL, model, shape, c, sz);
    else if (shape < 0 && !shape_only && m) pick3d_list(pick3d.cam, path, m, model, 0, c, sz);
  }
  lua_pop(L, 1);
}
static bool m4_invert(const float m[16], float o[16]) {   // (column-major, general)
  float inv[16];
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  if (fabsf(det) < 1e-20f) return false;
  for (int i = 0; i < 16; i++) o[i] = inv[i] / det;
  return true;
}
static void m4_point(const float m[16], const float p[3], float w, float o[3]) {
  for (int a = 0; a < 3; a++) o[a] = m[a] * p[0] + m[4 + a] * p[1] + m[8 + a] * p[2] + m[12 + a] * w;
}
static bool ray_box(const float O[3], const float D[3], const float lo[3], const float hi[3], float *t0) {   // (slabs) -> entered at t0 >= 0?
  float tn = -1e30f, tf = 1e30f;
  for (int a = 0; a < 3; a++) {
    if (fabsf(D[a]) < 1e-12f) { if (O[a] < lo[a] || O[a] > hi[a]) return false; continue; }
    float u = (lo[a] - O[a]) / D[a], v = (hi[a] - O[a]) / D[a];
    if (u > v) { float k = u; u = v; v = k; }
    if (u > tn) tn = u;
    if (v < tf) tf = v;
    if (tn > tf || tf < 0) return false;
  }
  *t0 = tn > 0 ? tn : 0;
  return true;
}
static bool ray_tri(const float O[3], const float D[3], const float *a, const float *b, const float *c, float *t) {   // (Moller-Trumbore: front faces, as drawn: counter-clockwise; a back face isn't seen, nor picked)
  float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
  float p[3] = { D[1] * e2[2] - D[2] * e2[1], D[2] * e2[0] - D[0] * e2[2], D[0] * e2[1] - D[1] * e2[0] };
  float det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
  if (det < 1e-12f) return false;
  float inv = 1 / det, s[3] = { O[0] - a[0], O[1] - a[1], O[2] - a[2] };
  float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * inv;
  if (u < 0 || u > 1) return false;
  float q[3] = { s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0] };
  float v = (D[0] * q[0] + D[1] * q[1] + D[2] * q[2]) * inv;
  if (v < 0 || u + v > 1) return false;
  *t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;
  return *t >= 0;
}
// a ray (world: O + t D) against one listed thing -> hit, its t
static bool pick3d_test(const Pick3D *e, const float O[3], const float D[3], float *t) {
  float inv[16], o[3], d[3];
  if (!m4_invert(e->model, inv)) return false;
  m4_point(inv, O, 1, o); m4_point(inv, D, 0, d);   // (the node's own space: the same t)
  if (e->shape == 1) {
    float lo[3] = { e->c[0] - e->s[0], e->c[1] - e->s[1], e->c[2] - e->s[2] }, hi[3] = { e->c[0] + e->s[0], e->c[1] + e->s[1], e->c[2] + e->s[2] };
    return ray_box(o, d, lo, hi, t);
  }
  if (e->shape == 2) {
    float oc[3] = { o[0] - e->c[0], o[1] - e->c[1], o[2] - e->c[2] };
    float A = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], B = 2 * (oc[0] * d[0] + oc[1] * d[1] + oc[2] * d[2]), C = oc[0] * oc[0] + oc[1] * oc[1] + oc[2] * oc[2] - e->s[0] * e->s[0];
    float disc = B * B - 4 * A * C;
    if (A < 1e-20f || disc < 0) return false;
    float r = sqrtf(disc), t1 = (-B - r) / (2 * A), t2 = (-B + r) / (2 * A);
    *t = t1 >= 0 ? t1 : t2;
    return *t >= 0;
  }
  const Mesh3D *m = e->m;
  pose3d_cpu((Mesh3D *)m);                         // (skinned on the GPU: its vertices posed here now, to be hit)
  float tb;
  if (!m || !ray_box(o, d, m->bmin, m->bmax, &tb)) return false;   // (its box first: missed, no triangles)
  float best = 1e30f;
  for (int q = 0; q + 2 < m->ni; q += 3) {
    unsigned a = m->idx[q], b = m->idx[q + 1], c = m->idx[q + 2];
    if (a >= (unsigned)m->nv || b >= (unsigned)m->nv || c >= (unsigned)m->nv) continue;
    float tt;
    if (ray_tri(o, d, &m->pos[a * 3], &m->pos[b * 3], &m->pos[c * 3], &tt) && tt < best) best = tt;
  }
  if (best >= 1e30f) return false;
  *t = best;
  return true;
}
// the ray through a camera's picture at (u, v) (0..1, its top left 0) -> nearest path | NULL; *t its distance (the ray's)
static const char *pick3d_ray(const Cam3D *cam, float u, float v, float *tbest) {
  float inv[16];
  if (!cam->np3 || !m4_invert(cam->pvp, inv)) return NULL;
  float nx = u * 2 - 1, ny = 1 - v * 2;
  float a4[4] = { nx, ny, 0, 1 }, b4[4] = { nx, ny, 1, 1 }, A[4], B[4];
  for (int r = 0; r < 4; r++) { A[r] = inv[r] * a4[0] + inv[4 + r] * a4[1] + inv[8 + r] * a4[2] + inv[12 + r]; B[r] = inv[r] * b4[0] + inv[4 + r] * b4[1] + inv[8 + r] * b4[2] + inv[12 + r]; }
  if (fabsf(A[3]) < 1e-12f || fabsf(B[3]) < 1e-12f) return NULL;
  float O[3] = { A[0] / A[3], A[1] / A[3], A[2] / A[3] }, D[3] = { B[0] / B[3] - O[0], B[1] / B[3] - O[1], B[2] / B[3] - O[2] };
  const char *best = NULL;
  float bt = 1e30f;
  for (int i = 0; i < cam->np3; i++) {
    float t;
    if (pick3d_test(&cam->p3[i], O, D, &t) && t < bt) { bt = t; best = cam->p3[i].path; }
  }
  if (tbest) *tbest = bt;
  return best;
}
static const char *pick3d_at(float x, float y, SDL_FRect *cr, char *cam_path, size_t cap) {   // (picking.h's hook: picking's coordinates)
  Cam3D *top = NULL;
  Uint64 now = SDL_GetTicks();
  for (int i = 0; i < (int)SDL_arraysize(cams3d); i++) {   // (the last drawn under it: on top)
    Cam3D *c = &cams3d[i];
    const SDL_FRect *r = &c->rect;
    if (!c->path[0] || !c->np3 || now - (c->used - 1) > 1000) continue;
    if (x < r->x || y < r->y || x >= r->x + r->w || y >= r->y + r->h) continue;
    if (!top || c->used >= top->used) top = c;
  }
  if (!top) return NULL;
  Mat M = top->pM;
  float det = M.a * M.d - M.b * M.c;
  if (fabsf(det) < 1e-12f) return NULL;
  float px = x - M.tx, py = y - M.ty;
  float lx = (M.d * px - M.c * py) / det, ly = (-M.b * px + M.a * py) / det;   // (the picture's own place: its middle 0)
  float u = lx / top->pw2 + 0.5f, v = ly / top->ph2 + 0.5f;
  if (u < 0 || v < 0 || u > 1 || v > 1) return NULL;
  *cr = top->rect;
  SDL_strlcpy(cam_path, top->path, cap);
  return pick3d_ray(top, u, v, NULL);
}
// foliage3d: a node's scatter (runtime/foliage.lua, through boot.lua's viewer_foliage): every copy an item of
// the view, so the GPU draws a layer's copies instanced (render3d.h: one draw a part). The copies' places are
// read from Lua once a scatter (its items table: kept while its settings don't change), not every frame
static float g3_cam[9];                           // (the camera being drawn: eye, right, up; billboards face it)
static void g3_cam_set(const float eye[3], const float view[16]) {
  SDL_memcpy(g3_cam, eye, sizeof(float) * 3);
  g3_cam[3] = view[0]; g3_cam[4] = view[4]; g3_cam[5] = view[8]; g3_cam[6] = view[1]; g3_cam[7] = view[5]; g3_cam[8] = view[9];
}
static bool g_detached;                            // (SHIFT+F1 / the ESC menu's Detach: the game runs, its input is the editor's: picking, the gizmo, the fly camera)
static bool ed_editing(const Viewer *V) { return V->stopped || V->paused || g_detached; }   // (the game view's editing tools on)
static struct { bool on, autos, debug; int n; float d[8], cull; int shadow;
                float imp_from; int imp_axes, imp_views, imp_blend, imp_cell, imp_frames; } g3_lod;   // (/config lod, read a camera at a time: viewer_lod;
                                                   //  imp_from > 0: past it every mesh an impostor, the last level: lod.impostor)
static bool g3_grid;                               // (the editor's ground grid in GPU-drawn 3D views: stopped or paused, the gizmo's #; replay.c sets it)
static bool sel_covers(Viewer *V, const char *p);   // (ui.h: p selected, or under a selected node)
static bool is_selected(Viewer *V, const char *p);   // (ui.h: p one of the selection)
typedef struct { const void *items; int n, nmesh; char mesh[32][256]; float wind[32], fade[32]; unsigned char *layer; float *data; Uint64 used; } Foliage3D;   // data: a copy's local matrix (16), its tint (4)
static Foliage3D foliage3d[16];
static float foliage_arr(lua_State *L, int arr, int i) { lua_rawgeti(L, arr, i); float v = (float)lua_tonumber(L, -1); lua_pop(L, 1); return v; }
static int foliage3d_drawn;                        // (copies added this frame: host_camera3d's tests)
static void draw3d_foliage(Viewer *V, G3View *G, int c, const float M[16]) {
  lua_State *L = V->L;
  int top = lua_gettop(L);
  lua_getfield(L, c, "foliage3d");
  if (!lua_istable(L, -1)) { lua_settop(L, top); return; }
  int comp = lua_gettop(L);
  lua_getglobal(L, "viewer_foliage");
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_pushvalue(L, comp);
  if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) { lua_settop(L, top); return; }
  int it = lua_gettop(L);
  const void *key = lua_topointer(L, it);
  Foliage3D *F = NULL, *old = &foliage3d[0];
  for (int i = 0; i < (int)SDL_arraysize(foliage3d) && !F; i++) if (foliage3d[i].items == key && foliage3d[i].used) F = &foliage3d[i];
  if (!F) {                                        // (a new scatter, or its settings changed: read once)
    for (int i = 0; i < (int)SDL_arraysize(foliage3d); i++) if (foliage3d[i].used < old->used) old = &foliage3d[i];
    F = old;
    SDL_free(F->layer); SDL_free(F->data);
    SDL_zerop(F);
    int n = SDL_clamp((int)fnum(L, it, "n", 0), 0, 50000);
    F->layer = SDL_malloc((size_t)(n ? n : 1));
    F->data = SDL_malloc(sizeof(float) * 20 * (size_t)(n ? n : 1));
    if (!F->layer || !F->data) { SDL_free(F->layer); SDL_free(F->data); SDL_zerop(F); lua_settop(L, top); return; }
    lua_getfield(L, it, "meshes");
    if (lua_istable(L, -1)) for (int k = 1; k <= 32; k++) {
      lua_rawgeti(L, -1, k);
      if (lua_type(L, -1) == LUA_TSTRING) { SDL_strlcpy(F->mesh[k - 1], lua_tostring(L, -1), sizeof F->mesh[0]); F->nmesh = k; }
      lua_pop(L, 1);
    }
    lua_pop(L, 1);
    lua_getfield(L, it, "wind");                   // (a layer's wind, how far it stays whole)
    if (lua_istable(L, -1)) for (int k = 0; k < 32; k++) F->wind[k] = foliage_arr(L, lua_gettop(L), k + 1);
    lua_pop(L, 1);
    lua_getfield(L, it, "fade");
    if (lua_istable(L, -1)) for (int k = 0; k < 32; k++) F->fade[k] = foliage_arr(L, lua_gettop(L), k + 1);
    lua_pop(L, 1);
    static const char *names[13] = { "part", "x", "y", "z", "rx", "ry", "rz", "sx", "sy", "sz", "r", "g", "b" };   // (part: which of meshes)
    int arr[13];
    for (int k = 0; k < 13; k++) { lua_getfield(L, it, names[k]); if (!k && !lua_istable(L, -1)) { lua_pop(L, 1); lua_getfield(L, it, "layer"); } arr[k] = lua_gettop(L); }
    for (int i = 0; i < n; i++) {
      float v[13];
      for (int k = 0; k < 13; k++) v[k] = lua_istable(L, arr[k]) ? foliage_arr(L, arr[k], i + 1) : 0;
      int li = (int)v[0] - 1;
      F->layer[i] = (unsigned char)(li >= 0 && li < 32 ? li : 255);
      float *d = &F->data[i * 20];
      m4_trs(v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], d);
      d[16] = v[10]; d[17] = v[11]; d[18] = v[12]; d[19] = 1;
    }
    F->items = key; F->n = n;
  }
  F->used = SDL_GetTicks() + 1;
  Mesh3D *mm[32] = { 0 };
  for (int k = 0; k < F->nmesh; k++) mm[k] = F->mesh[k][0] ? mesh3d_get(V, F->mesh[k]) : NULL;
  for (int i = 0; i < F->n; i++) {
    int li = F->layer[i];
    if (li >= F->nmesh || !mm[li]) continue;
    float W[16];
    m4_mul(M, &F->data[i * 20], W);
    G3Item *gi = g3_add(G, mm[li], W, &F->data[i * 20 + 16], NULL);
    if (gi) { gi->sway = F->wind[li]; gi->fade = F->fade[li]; foliage3d_drawn++; }
  }
  lua_settop(L, top);
}
// landscape3d: a node's height field (runtime/landscape.lua, through boot.lua's viewer_landscape): one mesh
// (mesh3d.h land3d_get), its heights and colours read from Lua when its version changes; picked as a mesh is
static int land3d_drawn;                           // (landscapes drawn this frame: tests)
static Mesh3D *land3d_from_lua(lua_State *L, int it, const char *key) {   // a land table (nx, nz, w, d, h, c, ver) -> its mesh
  g_land3d_loading = false;
  int nx = (int)fnum(L, it, "nx", 0), nz = (int)fnum(L, it, "nz", 0);
  unsigned ver = (unsigned)fnum(L, it, "ver", 0);
  if (nx < 2 || nz < 2 || nx > 1025 || nz > 1025) return NULL;
  for (int i = 0; i < (int)SDL_arraysize(lands3d); i++)   // (as it was: not read again)
    if (lands3d[i].m.ok && lands3d[i].ver == ver && !strcmp(lands3d[i].key, key) && lands3d[i].m.nv == nx * nz) { lands3d[i].used = SDL_GetTicks() + 1; return &lands3d[i].m; }
  int n = nx * nz;
  float *h = SDL_malloc(sizeof(float) * (size_t)n);
  Uint32 *c = SDL_malloc(sizeof(Uint32) * (size_t)n);
  if (!h || !c) { SDL_free(h); SDL_free(c); return NULL; }
  lua_getfield(L, it, "h"); lua_getfield(L, it, "c");
  int ha = lua_gettop(L) - 1, ca = ha + 1;
  for (int k = 0; k < n; k++) {
    lua_rawgeti(L, ha, k + 1); h[k] = (float)lua_tonumber(L, -1); lua_pop(L, 1);
    if (lua_istable(L, ca)) { lua_rawgeti(L, ca, k + 1); c[k] = (Uint32)lua_tointeger(L, -1); lua_pop(L, 1); } else c[k] = 0x7f9a5a;
  }
  lua_pop(L, 2);
  Mesh3D *m = land3d_get(key, ver, nx, nz, (float)fnum(L, it, "w", 1), (float)fnum(L, it, "d", 1), h, c);
  SDL_free(h); SDL_free(c);
  return m;
}
static void pick3d_record(lua_State *L, int node, int comp, const Mesh3D *m, const float model[16], bool shape_only);
static void draw3d_landscape(Viewer *V, G3View *G, int node, int c, const float M[16]) {
  lua_State *L = V->L;
  int top = lua_gettop(L);
  lua_getfield(L, c, "landscape3d");
  if (!lua_istable(L, -1)) { lua_settop(L, top); return; }
  int comp = lua_gettop(L);
  lua_getglobal(L, "viewer_landscape");
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_pushvalue(L, comp);
  if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) { lua_settop(L, top); return; }
  char key[64];
  SDL_snprintf(key, sizeof key, "land:%p", lua_topointer(L, -1));
  Mesh3D *m = land3d_from_lua(L, lua_gettop(L), key);
  if (!m && g_land3d_loading && g_ph.landscape) {  // being made (jobs.h): a flat plane its size (/config placeholders.landscape)
    Mesh3D *pm = mesh3d_get(V, "plane");
    if (pm) {
      float S[16], PM[16];
      m4_trs(0, 0, 0, 0, 0, 0, (float)fnum(L, lua_gettop(L), "w", 1), 1, (float)fnum(L, lua_gettop(L), "d", 1), S);
      m4_mul(M, S, PM);
      static const float green[4] = { 0.5f, 0.6f, 0.45f, 1 };
      g3_add(G, pm, PM, green, NULL);
    }
  }
  if (m) {
    float tint[4] = { 1, 1, 1, 1 };
    G3Item *gi = g3_add(G, m, M, tint, NULL);
    if (gi && V->selected[0] && pick3d.on) {
      lua_getfield(L, node, "path");
      const char *np = lua_tostring(L, -1);
      gi->outline = np && sel_covers(V, np);
      lua_pop(L, 1);
    }
    pick3d_record(L, node, c, m, M, false);
    land3d_drawn++;
  }
  lua_settop(L, top);
}
// impostors (2026-12, docs/3D.md §35): mesh = { "tree.glb", impostor = { from = 40, axes = "y", views = 8, blend = 2,
// cell = 128 } }: past `from` metres the mesh is drawn as a quad facing the camera, its picture taken from the view
// nearest the camera's direction (in the node's own space: it turns with the node), `blend` of the nearest
// cross-faded. The views (made once, by the CPU's rasterizer, orthographic, its rest pose, lit as the thumbnails:
// kept a mesh and settings): axes "y" (views round y, level: characters, trees), "xy" (a hemisphere: seen from above
// too), "xyz" (all round); views: those on the widest ring (4..64). "y": `views` cells; the hemisphere and the sphere
// an octahedral grid of G x G (G = views / 4 + 1 and views / 2 + 1: no cells wasted at the poles). blend: 1 the
// nearest; 2 the two nearest; 3 a triangle of the grid; 4 its quad ("y": 2 at most). A metre or so past `from`
// (from * 5%, 2 m at least) the picture fades in over the mesh, then the mesh goes. The GPU's: unlit (the
// lighting is the picture's), blended; the CPU's: a lit quad, its texture tested at 0.5. No shadow.
typedef struct {
  char key[300];
  const Mesh3D *m;                                 // (its mesh, as read: made again when that changes)
  int axes, views, cell, n, grid;                  // (axes: 1 y, 2 xy, 3 xyz; n: views taken; grid: G for 2, 3)
  int clip, frames;                                // (animated: its clip (0-based), `frames` pictures of it a view, frame f's view v at f * n + v; 0: the rest pose)
  float c[3], r;                                   // (its bounds' centre and radius, the mesh's space)
  Tex3D *tex;                                      // (n pictures, cell x cell, RGBA: the CPU's)
  SDL_GPUTexture **gt;                             // (unused: the GPU draws from the atlas)
  unsigned char *atlas;                            // (the GPU's: every view in one picture, cols x rows cells; its texture made when drawn)
  unsigned char *mips[8]; int nmips;               // (its smaller levels: mips[0] the atlas itself; down to 8 px a cell)
  float *crop;                                     // (each picture's solid part: u0, v0, u1, v1 of its cell: the quad drawn that small)
  int cols, aw, ah;
  SDL_GPUTexture *atlas_gt;
  unsigned used;                                   // (g_fx_frame + 1 when last drawn: the least recently used one makes way)
  unsigned ver, gen;                               // (its mesh's version, as baked; its bake's number)
  bool baking, failed;                             // (its pictures being made off the main thread; couldn't be made)
  struct Job_ *job;                                // (that bake: cancelled if the slot goes first)
} Impostor;
static Impostor impostors[64];
static bool imp_debug;                             // (the impostor being drawn: tinted, impostor.debug)
static int nimpostors;
static void imp_dir(const Impostor *im, int i, float d[3]) {   // view i -> its direction, from the mesh's centre out
  if (im->axes == 1) {
    float a = (float)i / (float)im->n * 2 * SDL_PI_F;
    d[0] = sinf(a); d[1] = 0; d[2] = cosf(a);
    return;
  }
  int G = im->grid, gx = i % G, gy = i / G;
  float u = 2.f * gx / (G - 1) - 1, v = 2.f * gy / (G - 1) - 1;
  if (im->axes == 2) {                             // (the hemisphere: a diamond turned to a square)
    float x = (u + v) / 2, z = (u - v) / 2;
    d[0] = x; d[2] = z; d[1] = 1 - fabsf(x) - fabsf(z);
  } else {                                         // (the sphere: the octahedron unfolded)
    d[0] = u; d[2] = v; d[1] = 1 - fabsf(u) - fabsf(v);
    if (d[1] < 0) { float x = d[0], z = d[2]; d[0] = (1 - fabsf(z)) * (x >= 0 ? 1 : -1); d[2] = (1 - fabsf(x)) * (z >= 0 ? 1 : -1); }
  }
  v3_norm(d);
}
static void imp_uv(const Impostor *im, const float d[3], float *fu, float *fv) {   // a direction -> its grid's place (0..G-1)
  float s = fabsf(d[0]) + fabsf(d[1]) + fabsf(d[2]);
  float x = d[0] / s, y = d[1] / s, z = d[2] / s, u, v;
  if (im->axes == 2) { if (y < 0) { float k = 1 / (fabsf(x) + fabsf(z) + 1e-9f); x *= k; z *= k; } u = x + z; v = x - z; }
  else {
    u = x; v = z;
    if (y < 0) { u = (1 - fabsf(z)) * (x >= 0 ? 1 : -1); v = (1 - fabsf(x)) * (z >= 0 ? 1 : -1); }
  }
  int G = im->grid;
  *fu = SDL_clamp((u + 1) / 2 * (G - 1), 0, G - 1);
  *fv = SDL_clamp((v + 1) / 2 * (G - 1), 0, G - 1);
}
// The views are made off the main thread (jobs.h): imp_get starts the job and says "not yet" (NULL); meanwhile the
// caller draws the mesh, or another set of the mesh's pictures ready already (imp_ready: its other views, cell),
// and the job's result is put in place by jobs_poll on a later frame. The job works on a copy of the mesh (the
// cache may read it again or drop it meanwhile).
typedef struct {
  unsigned gen;                                    // (which bake: the slot's, when it began; a slot made again since: thrown away)
  Mesh3D m;                                        // (a copy: what r3_draw reads)
  int axes, n, grid, cell, frames;
  float **fpos, **fnrm;                            // (animated: each frame's vertices, posed on the main thread: frames of them)
  float c[3], r;
  Tex3D *tex; unsigned char *atlas; int cols, aw, ah, made;   // (the result: n * max(frames, 1) pictures)
  unsigned char *mips[8]; int nmips; float *crop;
} ImpBake;
static unsigned imp_gen;
static void imp_bake_free(ImpBake *b, bool results) {
  for (int f = 0; f < b->frames; f++) { if (b->fpos) SDL_free(b->fpos[f]); if (b->fnrm) SDL_free(b->fnrm[f]); }
  SDL_free(b->fpos); SDL_free(b->fnrm);
  SDL_free(b->m.pos); SDL_free(b->m.nrm); SDL_free(b->m.uv); SDL_free(b->m.col); SDL_free(b->m.idx); SDL_free(b->m.parts);
  for (int i = 0; i < b->m.ntex; i++) SDL_free(b->m.tex[i].rgba);
  SDL_free(b->m.tex);
  if (results) {
    for (int i = 0; i < b->made; i++) SDL_free(b->tex[i].rgba);
    SDL_free(b->tex); SDL_free(b->atlas);
    for (int l = 1; l < b->nmips; l++) SDL_free(b->mips[l]);
    SDL_free(b->crop);
  }
  SDL_free(b);
}
static bool imp_copy_mesh(Mesh3D *o, const Mesh3D *m) {   // (the parts r3_draw reads; textures too)
  SDL_zerop(o);
  o->nv = m->nv; o->ni = m->ni; o->nparts = m->nparts; o->ok = m->ok;
  SDL_memcpy(o->bmin, m->bmin, sizeof o->bmin); SDL_memcpy(o->bmax, m->bmax, sizeof o->bmax);
  o->pos = SDL_malloc((size_t)m->nv * 3 * sizeof(float)); o->nrm = SDL_malloc((size_t)m->nv * 3 * sizeof(float));
  o->uv = SDL_malloc((size_t)m->nv * 2 * sizeof(float)); o->col = SDL_malloc((size_t)m->nv * 4);
  o->idx = SDL_malloc((size_t)m->ni * sizeof(unsigned)); o->parts = SDL_malloc((size_t)SDL_max(1, m->nparts) * sizeof(Part3D));
  if (!o->pos || !o->nrm || !o->uv || !o->col || !o->idx || !o->parts) return false;
  SDL_memcpy(o->pos, m->pos, (size_t)m->nv * 3 * sizeof(float)); SDL_memcpy(o->nrm, m->nrm, (size_t)m->nv * 3 * sizeof(float));
  SDL_memcpy(o->uv, m->uv, (size_t)m->nv * 2 * sizeof(float)); SDL_memcpy(o->col, m->col, (size_t)m->nv * 4);
  SDL_memcpy(o->idx, m->idx, (size_t)m->ni * sizeof(unsigned)); SDL_memcpy(o->parts, m->parts, (size_t)m->nparts * sizeof(Part3D));
  if (m->ntex) {
    o->tex = SDL_calloc((size_t)m->ntex, sizeof(Tex3D));
    if (!o->tex) return false;
    o->ntex = m->ntex;
    for (int i = 0; i < m->ntex; i++) {
      o->tex[i] = m->tex[i];
      o->tex[i].rgba = NULL;
      if (!m->tex[i].rgba) continue;
      size_t sz = (size_t)m->tex[i].w * m->tex[i].h * 4;
      if (!(o->tex[i].rgba = SDL_malloc(sz))) return false;
      SDL_memcpy(o->tex[i].rgba, m->tex[i].rgba, sz);
    }
  }
  return true;
}
static void imp_dir_of(int axes, int n, int grid, int i, float d[3]) {   // (imp_dir, for a bake: no slot)
  Impostor t; t.axes = axes; t.n = n; t.grid = grid;
  imp_dir(&t, i, d);
}
static void imp_bake_run(Job *j, void *ctx) {      // (on a worker: the pictures, then the atlas)
  ImpBake *b = (ImpBake *)ctx;
  R3Target T = { 0 };
  static const unsigned char clear[4] = { 0, 0, 0, 0 };
  R3Light Lt;
  SDL_zero(Lt);
  Lt.ambient[0] = Lt.ambient[1] = Lt.ambient[2] = 0.45f;   // (as the thumbnails: the sun from above, front-left)
  Lt.sun_dir[0] = -0.4f; Lt.sun_dir[1] = -1; Lt.sun_dir[2] = -0.3f; v3_norm(Lt.sun_dir);
  Lt.sun_col[0] = Lt.sun_col[1] = Lt.sun_col[2] = 0.8f;
  static const float white[4] = { 1, 1, 1, 1 };
  float I[16];
  m4_identity(I);
  int cell = b->cell, nf = SDL_max(b->frames, 1), total = b->n * nf;
  b->tex = (Tex3D *)SDL_calloc((size_t)total, sizeof(Tex3D));
  if (!b->tex) return;
  float *rest_pos = b->m.pos, *rest_nrm = b->m.nrm;
  for (int k = 0; k < total && !jobs_cancelled(j); k++) {
    int f = k / b->n, i = k % b->n;
    if (b->frames) { b->m.pos = b->fpos[f]; b->m.nrm = b->fnrm[f]; }   // (that frame's pose)
    float d[3], eye[3], up[3] = { 0, 1, 0 }, view[16], proj[16], vp[16];
    imp_dir_of(b->axes, b->n, b->grid, i, d);
    if (fabsf(d[1]) > 0.999f) { up[0] = 0; up[1] = 0; up[2] = d[1] > 0 ? -1 : 1; }   // (straight above: north up)
    for (int k = 0; k < 3; k++) eye[k] = b->c[k] + d[k] * b->r * 3;
    m4_look_at(eye, b->c, up, view);
    m4_ortho(-b->r, b->r, -b->r, b->r, b->r, b->r * 5, proj);
    m4_mul(proj, view, vp);
    if (!r3_begin(&T, cell, cell, clear)) break;
    r3_draw(&T, &b->m, I, vp, white, &Lt, NULL);
    b->tex[k].w = b->tex[k].h = cell;
    if (!(b->tex[k].rgba = (unsigned char *)SDL_malloc((size_t)cell * cell * 4))) break;
    SDL_memcpy(b->tex[k].rgba, T.rgba, (size_t)cell * cell * 4);
    b->made = k + 1;
  }
  b->m.pos = rest_pos; b->m.nrm = rest_nrm;
  SDL_free(T.rgba); SDL_free(T.depth);
  if (b->made < total) return;                     // (cancelled, or out of memory: not used)
  b->cols = (int)SDL_ceilf(sqrtf((float)total));   // (the atlas: the views in rows (every frame's), for the GPU: a kind's copies, one draw)
  int rows = (total + b->cols - 1) / b->cols;
  b->aw = b->cols * cell; b->ah = rows * cell;
  b->atlas = (unsigned char *)SDL_calloc((size_t)b->aw * b->ah, 4);
  if (b->atlas) for (int i = 0; i < total; i++) {
    int cx = (i % b->cols) * cell, cy = (i / b->cols) * cell;
    for (int y = 0; y < cell; y++) SDL_memcpy(&b->atlas[((size_t)(cy + y) * b->aw + cx) * 4], &b->tex[i].rgba[(size_t)y * cell * 4], (size_t)cell * 4);
  }
  if (!b->atlas) return;
  b->crop = SDL_malloc(sizeof(float) * 4 * (size_t)total);   // (each picture's solid part, a texel round it: its quad drawn no bigger)
  for (int i = 0; b->crop && i < total; i++) {
    const unsigned char *px = b->tex[i].rgba;
    int x0 = cell, y0 = cell, x1 = -1, y1 = -1;
    for (int y = 0; y < cell; y++) for (int x = 0; x < cell; x++)
      if (px[((size_t)y * cell + x) * 4 + 3] >= 16) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    float *c = &b->crop[i * 4];
    if (x1 < 0) { c[0] = c[1] = 0.5f; c[2] = c[3] = 0.5f; continue; }   // (nothing there: no quad)
    x0 = SDL_max(0, x0 - 1); y0 = SDL_max(0, y0 - 1); x1 = SDL_min(cell - 1, x1 + 1); y1 = SDL_min(cell - 1, y1 + 1);
    c[0] = (float)x0 / cell; c[1] = (float)y0 / cell; c[2] = (float)(x1 + 1) / cell; c[3] = (float)(y1 + 1) / cell;
  }
  b->mips[0] = b->atlas; b->nmips = 1;             // (smaller levels, each a cell's 2 x 2 texels in one: colour by alpha, so
  for (int l = 1; l < 8 && (cell >> l) >= 8; l++) {   //  the clear ones don't darken the edges; cells stay in place)
    int pw = b->aw >> (l - 1), ph = b->ah >> (l - 1), w2 = pw / 2, h2 = ph / 2;
    const unsigned char *src = b->mips[l - 1];
    unsigned char *dst = SDL_malloc((size_t)w2 * h2 * 4);
    if (!dst) break;
    for (int y = 0; y < h2; y++) for (int x = 0; x < w2; x++) {
      int r = 0, g = 0, bl = 0, a = 0;
      for (int k = 0; k < 4; k++) {
        const unsigned char *q = &src[((size_t)(y * 2 + k / 2) * pw + x * 2 + k % 2) * 4];
        r += q[0] * q[3]; g += q[1] * q[3]; bl += q[2] * q[3]; a += q[3];
      }
      unsigned char *o = &dst[((size_t)y * w2 + x) * 4];
      if (a) { o[0] = (unsigned char)(r / a); o[1] = (unsigned char)(g / a); o[2] = (unsigned char)(bl / a); } else o[0] = o[1] = o[2] = 0;
      o[3] = (unsigned char)(a / 4);
    }
    b->mips[l] = dst; b->nmips = l + 1;
  }
}
static void imp_bake_done(Job *j, void *ctx, bool cancelled) {   // (on the main thread: into its slot, if that still wants it)
  (void)j;
  ImpBake *b = (ImpBake *)ctx;
  Impostor *im = NULL;
  for (int i = 0; i < nimpostors && !im; i++) if (impostors[i].baking && impostors[i].gen == b->gen) im = &impostors[i];
  if (cancelled || !im || b->made < b->n * SDL_max(b->frames, 1) || !b->atlas) {
    if (im) { im->baking = false; im->failed = true; }   // (out of memory: drawn as its mesh, not tried again till the mesh changes)
    imp_bake_free(b, true);
    return;
  }
  im->tex = b->tex; im->atlas = b->atlas; im->cols = b->cols; im->aw = b->aw; im->ah = b->ah;
  SDL_memcpy(im->mips, b->mips, sizeof im->mips); im->nmips = b->nmips; im->crop = b->crop;
  b->nmips = 0; b->crop = NULL;
  im->n = b->n; im->frames = b->frames; im->baking = false;
  b->tex = NULL; b->atlas = NULL; b->made = 0;
  imp_bake_free(b, false);
}
static void imp_slot_free(Impostor *im) {
  if (im->baking && im->job) jobs_cancel(im->job);
  for (int i = 0; i < im->n * SDL_max(im->frames, 1); i++) SDL_free(im->tex[i].rgba);
  SDL_free(im->tex); SDL_free(im->atlas);
  for (int l = 1; l < im->nmips; l++) SDL_free(im->mips[l]);
  SDL_free(im->crop);
  if (im->atlas_gt) SDL_ReleaseGPUTexture(g_gpu, im->atlas_gt);
  SDL_zerop(im);
}
// another set of the mesh's pictures, ready (other views, cell): drawn while the one asked for is made
static Impostor *imp_ready(const Mesh3D *m, const char *name, int axes) {
  char pre[300];
  int np = SDL_snprintf(pre, sizeof pre, "%s|%d|", name, axes);
  Impostor *best = NULL;
  for (int i = 0; i < nimpostors; i++) {
    Impostor *im = &impostors[i];
    if (im->n && !im->baking && im->m == m && !strncmp(im->key, pre, (size_t)np) && (!best || im->used > best->used)) best = im;
  }
  if (best) best->used = g_fx_frame + 1;
  return best;
}
static Impostor *imp_get_slow(const Mesh3D *m, const char *name, int axes, int views, int cell, int clip, int frames, Impostor **slot);
// the slot for a mesh and settings: a cache by the mesh's address first (thousands of copies a frame: no key made, no
// slots compared by name), else imp_get_slow
static struct { const Mesh3D *m; int axes, views, cell, clip, frames; Impostor *im; unsigned gen; } imp_cache[256];
static Impostor *imp_get(const Mesh3D *m, const char *name, int axes, int views, int cell, int clip, int frames) {
  unsigned h = (unsigned)(((uintptr_t)m >> 4) * 2654435761u + (unsigned)(axes * 31 + views * 7 + cell * 3 + clip * 131 + frames * 17)) & 255;
  Impostor *im = imp_cache[h].im;
  if (im && imp_cache[h].m == m && imp_cache[h].axes == axes && imp_cache[h].views == views && imp_cache[h].cell == cell &&
      imp_cache[h].clip == clip && imp_cache[h].frames == frames && im->gen == imp_cache[h].gen && im->m == m && im->ver == m->version) {
    im->used = g_fx_frame + 1;
    return im->n && !im->baking ? im : NULL;
  }
  Impostor *slot = NULL;
  Impostor *r = imp_get_slow(m, name, axes, views, cell, clip, frames, &slot);
  if (slot && slot->gen) {                         // (its slot, made or being made: remembered)
    imp_cache[h].m = m; imp_cache[h].axes = axes; imp_cache[h].views = views; imp_cache[h].cell = cell; imp_cache[h].clip = clip;
    imp_cache[h].frames = frames; imp_cache[h].im = slot; imp_cache[h].gen = slot->gen;
  }
  return r;
}
static Impostor *imp_get_slow(const Mesh3D *m, const char *name, int axes, int views, int cell, int clip, int frames, Impostor **slot) {
  char key[300];
  SDL_snprintf(key, sizeof key, "%s|%d|%d|%d|%d|%d", name, axes, views, cell, clip, frames);
  Impostor *im = NULL;
  for (int i = 0; i < nimpostors && !im; i++) if (!strcmp(impostors[i].key, key)) im = &impostors[i];
  unsigned now = g_fx_frame + 1;
  if (im && im->m == m && im->ver == m->version) { im->used = now; *slot = im; return im->n && !im->baking ? im : NULL; }
  if (!im) {
    if (nimpostors < (int)SDL_arraysize(impostors)) im = &impostors[nimpostors++];
    else for (int i = 0; i < nimpostors; i++)    // (64 kinds and settings at most: the one drawn longest ago goes, never one
      if (impostors[i].used != now && (!im || impostors[i].used < im->used)) im = &impostors[i];   // drawn this frame)
    if (!im) return NULL;
  }
  imp_slot_free(im);                               // (a bake on its way for it: not wanted any more)
  *slot = im;
  SDL_strlcpy(im->key, key, sizeof im->key);
  im->m = m; im->ver = m->version; im->axes = axes; im->views = views; im->cell = cell; im->used = now;
  im->clip = clip; im->frames = 0;                 // (frames: set when its pictures are in)
  int n = axes == 1 ? views : 0, grid = 0;
  if (axes != 1) { grid = axes == 2 ? views / 4 + 1 : views / 2 + 1; n = grid * grid; }
  im->grid = grid;
  if (n * SDL_max(frames, 1) > 2048 || !m->ok || !m->nv) { im->failed = true; return NULL; }
  ImpBake *b = (ImpBake *)SDL_calloc(1, sizeof(ImpBake));
  if (!b || !imp_copy_mesh(&b->m, m)) { if (b) imp_bake_free(b, true); im->failed = true; return NULL; }
  float bmin[3], bmax[3];                          // (its bounds: every frame's, so a cell holds them all)
  SDL_memcpy(bmin, m->bmin, sizeof bmin); SDL_memcpy(bmax, m->bmax, sizeof bmax);
  if (frames > 0 && clip >= 0 && clip < m->nclips) {   // (animated: each frame posed here, the clip spread over `frames`)
    b->fpos = SDL_calloc((size_t)frames, sizeof(float *)); b->fnrm = SDL_calloc((size_t)frames, sizeof(float *));
    float *mats = m->nbinds ? SDL_malloc(sizeof(float) * 16 * (size_t)m->nbinds) : NULL;
    bool ok = b->fpos && b->fnrm && (mats || !m->nbinds);
    b->frames = ok ? frames : 0;
    float dur = m->clips[clip].duration;
    for (int f = 0; ok && f < frames; f++) {
      b->fpos[f] = SDL_malloc(sizeof(float) * 3 * (size_t)m->nv); b->fnrm[f] = SDL_malloc(sizeof(float) * 3 * (size_t)m->nv);
      if (!b->fpos[f] || !b->fnrm[f]) { ok = false; break; }
      float t = dur * (f + 0.5f) / frames;
      if (m->njoints && m->jnt && mats && mesh3d_pose(m, clip, t, true, mats, NULL)) mesh3d_skin(m, mats, m->pos, m->nrm, b->fpos[f], b->fnrm[f]);
      else { SDL_memcpy(b->fpos[f], m->pos, sizeof(float) * 3 * (size_t)m->nv); SDL_memcpy(b->fnrm[f], m->nrm, sizeof(float) * 3 * (size_t)m->nv); }
      for (int v = 0; v < m->nv; v++) for (int k = 0; k < 3; k++) {
        float p = b->fpos[f][v * 3 + k];
        if (p < bmin[k]) bmin[k] = p; if (p > bmax[k]) bmax[k] = p;
      }
    }
    SDL_free(mats);
    if (!ok) { imp_bake_free(b, true); im->failed = true; return NULL; }
  }
  for (int k = 0; k < 3; k++) im->c[k] = (bmin[k] + bmax[k]) / 2;
  float dx = bmax[0] - bmin[0], dy = bmax[1] - bmin[1], dz = bmax[2] - bmin[2];
  im->r = SDL_max(1e-3f, sqrtf(dx * dx + dy * dy + dz * dz) / 2);
  b->gen = im->gen = ++imp_gen;
  b->axes = axes; b->n = n; b->grid = grid; b->cell = cell; b->r = im->r;
  SDL_memcpy(b->c, im->c, sizeof b->c);
  im->baking = true;
  char jn[64];
  SDL_snprintf(jn, sizeof jn, "impostor %s", name);
  im->job = jobs_add(imp_bake_run, imp_bake_done, b, jn);   // (REPLAY_JOBS=0: made by now)
  return im->n && !im->baking ? im : NULL;
}
// a mesh's impostor drawn at M: up to 4 quads (blend), each its view's picture, alpha the view's weight times a
static void imp_draw(Viewer *V, G3View *G, const char *path, const Impostor *im, const float M[16], int blend, float a, int frame) {   // (path: its node's, for the outline; NULL: not wanted)
  float P[3];                                      // (its centre, in the world)
  for (int k = 0; k < 3; k++) P[k] = M[k] * im->c[0] + M[4 + k] * im->c[1] + M[8 + k] * im->c[2] + M[12 + k];
  float ax[3][3], sc = 0;                          // (its axes, unit; its biggest scale)
  for (int j = 0; j < 3; j++) {
    float l = sqrtf(M[j * 4] * M[j * 4] + M[j * 4 + 1] * M[j * 4 + 1] + M[j * 4 + 2] * M[j * 4 + 2]);
    sc = SDL_max(sc, l);
    for (int k = 0; k < 3; k++) ax[j][k] = l > 1e-9f ? M[j * 4 + k] / l : (j == k);
  }
  float e[3] = { g3_cam[0] - P[0], g3_cam[1] - P[1], g3_cam[2] - P[2] }, d[3];   // (the camera's direction, in its own space)
  for (int j = 0; j < 3; j++) d[j] = e[0] * ax[j][0] + e[1] * ax[j][1] + e[2] * ax[j][2];
  if (im->axes == 1) d[1] = 0;
  if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 1e-12f) d[2] = 1;
  v3_norm(d);
  int idx[4]; float w[4]; int nw = 0;
  if (im->axes == 1) {
    float f = atan2f(d[0], d[2]) / (2 * SDL_PI_F) * im->n;
    if (f < 0) f += im->n;
    int i0 = (int)SDL_floorf(f) % im->n, i1 = (i0 + 1) % im->n;
    float t = f - SDL_floorf(f);
    if (blend <= 1) { idx[0] = t < 0.5f ? i0 : i1; w[0] = 1; nw = 1; }
    else { idx[0] = t < 0.5f ? i0 : i1; w[0] = t < 0.5f ? 1 - t : t; idx[1] = t < 0.5f ? i1 : i0; w[1] = 1 - w[0]; nw = 2; }
  } else {
    float fu, fv;
    imp_uv(im, d, &fu, &fv);
    int G = im->grid, u0 = SDL_min((int)fu, G - 2), v0 = SDL_min((int)fv, G - 2);
    float tu = fu - u0, tv = fv - v0;
    int c4[4] = { v0 * G + u0, v0 * G + u0 + 1, (v0 + 1) * G + u0, (v0 + 1) * G + u0 + 1 };
    float w4[4] = { (1 - tu) * (1 - tv), tu * (1 - tv), (1 - tu) * tv, tu * tv };
    if (blend == 3) {                              // (the triangle of the cell it's in: barycentric)
      if (tu + tv <= 1) { idx[0] = c4[0]; w[0] = 1 - tu - tv; idx[1] = c4[1]; w[1] = tu; idx[2] = c4[2]; w[2] = tv; }
      else { idx[0] = c4[3]; w[0] = tu + tv - 1; idx[1] = c4[2]; w[1] = 1 - tu; idx[2] = c4[1]; w[2] = 1 - tv; }
      nw = 3;
    } else {
      for (int k = 0; k < 4; k++) { idx[k] = c4[k]; w[k] = w4[k]; }
      nw = 4;
    }
    for (int i = 0; i < nw; i++) for (int j = i + 1; j < nw; j++) if (w[j] > w[i]) { float t = w[i]; w[i] = w[j]; w[j] = t; int q = idx[i]; idx[i] = idx[j]; idx[j] = q; }
    int keep = blend <= 1 ? 1 : blend == 2 ? 2 : nw;
    float sum = 0;
    for (int i = 0; i < keep; i++) sum += w[i];
    for (int i = 0; i < keep; i++) w[i] = sum > 1e-6f ? w[i] / sum : (i == 0);
    nw = keep;
  }
  float R[3], U[3], F[3];                          // (the quad: "y" upright, turned about y; else facing the camera)
  if (im->axes == 1) {
    U[0] = 0; U[1] = 1; U[2] = 0;
    F[0] = e[0]; F[1] = 0; F[2] = e[2];
    float l = sqrtf(F[0] * F[0] + F[2] * F[2]);
    if (l < 1e-6f) { F[0] = 0; F[2] = 1; } else { F[0] /= l; F[2] /= l; }
    R[0] = F[2]; R[1] = 0; R[2] = -F[0];
  } else {
    SDL_memcpy(R, &g3_cam[3], sizeof R); SDL_memcpy(U, &g3_cam[6], sizeof U);
    F[0] = R[1] * U[2] - R[2] * U[1]; F[1] = R[2] * U[0] - R[0] * U[2]; F[2] = R[0] * U[1] - R[1] * U[0];
  }
  float s2 = im->r * 2 * sc;
  float W[16] = { R[0] * s2, R[1] * s2, R[2] * s2, 0, F[0], F[1], F[2], 0, -U[0] * s2, -U[1] * s2, -U[2] * s2, 0, P[0], P[1], P[2], 1 };
  static Mesh3D *pm;                               // (the quad: looked up once a frame, not once an impostor)
  static unsigned pm_frame;
  if (!pm || pm_frame != g_fx_frame) { pm = mesh3d_get(V, "plane"); pm_frame = g_fx_frame; }
  if (!pm) return;
  float acc = 0;
  for (int i = 0; i < nw; i++) {                   // (the heaviest first, opaque; each next over it by its share: their mix)
    if (w[i] <= 1e-4f) continue;
    acc += w[i];
    Impostor *mi = (Impostor *)im;
    int v = idx[i] + frame * im->n;               // (animated: that frame's views)
    bool gpu = gpu3d && G3.imp_pipe && mi->atlas;
    if (gpu && !mi->atlas_gt) mi->atlas_gt = mi->nmips > 1 ? g3_texture_mips(mi->aw, mi->ah, mi->nmips, mi->mips) : g3_texture(mi->aw, mi->ah, mi->atlas);
    float tint[4] = { 1, imp_debug ? 0.45f : 1, imp_debug ? 0.45f : 1, a * (i == 0 ? 1 : w[i] / acc) };
    const float *cr = gpu && mi->crop ? &mi->crop[v * 4] : NULL;   // (the GPU's: its quad as small as its solid part: less to fill)
    float Wc[16];
    if (cr) {
      if (cr[2] <= cr[0]) continue;                // (nothing there)
      float sw = cr[2] - cr[0], sh = cr[3] - cr[1], ou = (cr[0] + cr[2]) / 2 - 0.5f, ov = (cr[1] + cr[3]) / 2 - 0.5f;
      SDL_memcpy(Wc, W, sizeof Wc);
      for (int k = 0; k < 3; k++) { Wc[k] = W[k] * sw; Wc[8 + k] = W[8 + k] * sh; Wc[12 + k] = W[12 + k] + W[k] * ou + W[8 + k] * ov; }
    }
    G3Item *gi = g3_add(G, pm, cr ? Wc : W, tint, gpu ? mi->atlas_gt : NULL);
    if (!gi) continue;
    gi->cpu_tex = im->tex[v]; gi->has_cpu_tex = true;
    gi->noshadow = true;
    if (gpu) {                                     // (the nearest view solid, depth written; the others, or all while it
      gi->imp = i == 0 && a >= 1 ? 1 : 2;          //  fades in, blended over it: one draw a kind and a layer)
      gi->depth = e[0] * e[0] + e[1] * e[1] + e[2] * e[2];   // (its distance: the solid ones drawn near first)
      gi->part = gi->imp == 2 ? 3 : 0;
      float cx = (float)((v % mi->cols) * mi->cell), cy = (float)((v / mi->cols) * mi->cell);   // (its cell (its solid part), half a texel in: no bleeding)
      float u0 = cr ? cr[0] : 0, v0 = cr ? cr[1] : 0, u1 = cr ? cr[2] : 1, v1 = cr ? cr[3] : 1;
      gi->rect[0] = (cx + u0 * mi->cell + 0.5f) / mi->aw; gi->rect[1] = (cy + v0 * mi->cell + 0.5f) / mi->ah;
      gi->rect[2] = ((u1 - u0) * mi->cell - 1.f) / mi->aw; gi->rect[3] = ((v1 - v0) * mi->cell - 1.f) / mi->ah;
    }
    if (V->selected[0] && pick3d.on) {
      gi->outline = path && sel_covers(V, path);
    }
    if (!gpu3d) break;                             // (the CPU: the nearest alone, tested at 0.5)
  }
}
static void tg_note_2d(const char *path, Mat M);   // (tgizmo.h: the selection's place, for the transform gizmo)
static void tg_note_sel2(Mat M);
static void tg_note_sel3(const float M[16]);
static void tg_note_3d(const char *path, const float M[16], const float parent[16], int cam);
// a 3D node itself (not its children): its place (M: out), what it draws -> false: hidden (nothing drawn, M unset)
static bool draw3d_self(Viewer *V, R3Target *T, G3View *G, int node, const float parent[16], float M[16], const float vp[16], const R3Light *Lt) {
  lua_State *L = V->L;
  (void)T; (void)vp;
  if (!lua_checkstack(L, 12)) return false;
  node = absidx(L, node);
  int top = lua_gettop(L);
  lua_getfield(L, node, "c");
  int c = lua_gettop(L);
  if (!lua_istable(L, c)) { lua_settop(L, top); return false; }
  Uint64 cm = comp_mask_of(L, c);                  // (what it has: only those looked up; c: its store now)
  if ((cm & CM(CM_HIDDEN)) && fbool(L, c, "hidden")) { lua_settop(L, top); return false; }
  g_cm = cm;
  if (cm & CM_2D) g_3d_has2d = true;
  SDL_memcpy(M, parent, sizeof(float) * 16);
  if (cm & CM(CM_TRANSFORM3D)) lua_getfield(L, c, "transform3d"); else lua_pushnil(L);
  if (!lua_istable(L, -1) && (cm & CM(CM_XFORM3D))) { lua_pop(L, 1); lua_getfield(L, c, "xform3d"); }   // (its old name, set by a game's own code)
  Row *xr = row_of(L, -1);                         // (a typed one, columns.h: its row, its matrix kept till it's written)
  if (xr) {
    if (xr->cache_ver != xr->ver) {
      float v[10];
      static const float DEF[7] = { 0, 0, 0, 0, 0, 0, 1 };
      for (int k = 0; k < 7; k++) v[k] = (float)row_num(xr, k, DEF[k]);
      for (int k = 7; k < 10; k++) v[k] = (float)row_num(xr, k, v[6]);
      m4_trs(v[0], v[1], v[2], v[3], v[4], v[5], v[7], v[8], v[9], xr->cache);
      xr->cache_ver = xr->ver;
    }
    m4_mul(parent, xr->cache, M);
  } else if (lua_istable(L, -1)) {
    int t = lua_gettop(L);
    float v[10] = { 0, 0, 0, 0, 0, 0, 1, NAN, NAN, NAN }, Lm[16];   // (x y z rx ry rz s sx sy sz: one pass over what it has)
    lua_pushnil(L);
    while (lua_next(L, t)) {
      if (lua_type(L, -2) == LUA_TSTRING && lua_isnumber(L, -1)) {
        size_t n; const char *k = lua_tolstring(L, -2, &n);
        int i = -1;
        if (n == 1) i = k[0] == 'x' ? 0 : k[0] == 'y' ? 1 : k[0] == 'z' ? 2 : k[0] == 's' ? 6 : -1;
        else if (n == 2 && k[0] == 'r') i = k[1] == 'x' ? 3 : k[1] == 'y' ? 4 : k[1] == 'z' ? 5 : -1;
        else if (n == 2 && k[0] == 's') i = k[1] == 'x' ? 7 : k[1] == 'y' ? 8 : k[1] == 'z' ? 9 : -1;
        if (i >= 0) v[i] = (float)lua_tonumber(L, -1);
      }
      lua_pop(L, 1);
    }
    for (int k = 7; k < 10; k++) if (v[k] != v[k]) v[k] = v[6];
    m4_trs(v[0], v[1], v[2], v[3], v[4], v[5], v[7], v[8], v[9], Lm);
    m4_mul(parent, Lm, M);
  }
  if ((xr || lua_istable(L, -1)) && V->selected[0] && pick3d.on && pick3d.cam && !V->standalone) {   // (the selection: the gizmo goes there)
    lua_getfield(L, node, "path");
    const char *np = lua_tostring(L, -1);
    if (np && !strcmp(np, V->selected)) tg_note_3d(np, M, parent, (int)(pick3d.cam - cams3d));
    if (np && is_selected(V, np)) tg_note_sel3(M);   // (every one selected: their centre, Center's)
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
  if (cm & CM(CM_PARTICLES3D)) lua_getfield(L, c, "particles3d"); else lua_pushnil(L);   // particles3d = { "fire.pfx", scale = 0.01, seed =, ... }: an effect in 3D (runtime/particles.lua)
  if (lua_istable(L, -1)) {
    int pc = lua_gettop(L);
    lua_getglobal(L, "viewer_particles");
    lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
    lua_pushvalue(L, pc);
    lua_pushnumber(L, g_fx_dt); lua_pushboolean(L, 1); lua_pushnumber(L, M[12]); lua_pushnumber(L, M[13]); lua_pushnumber(L, M[14]); lua_pushinteger(L, g_fx_frame);
    if (lua_pcall(L, 8, 3, 0) == 0 && !lua_isnil(L, -3)) {
      const float *ff;
      int arr = lua_gettop(L) - 2, n = fx_count(L, arr, &ff);
      bool add = lua_isstring(L, -2) && !strcmp(lua_tostring(L, -2), "add"), square = lua_toboolean(L, -1);
      Mesh3D *pm = mesh3d_get(V, "plane");
      SDL_GPUTexture *tex = NULL;
      if (gpu3d) {
        if (!G3.soft) {                            // (a soft disc, white: made once)
          enum { N = 32 };
          static unsigned char px[N * N * 4];
          for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            float dx = (x + 0.5f) / N * 2 - 1, dy = (y + 0.5f) / N * 2 - 1, a = SDL_clamp(1 - sqrtf(dx * dx + dy * dy), 0, 1);
            a = a * a * (3 - 2 * a);
            unsigned char *q = &px[(y * N + x) * 4]; q[0] = q[1] = q[2] = 255; q[3] = (unsigned char)(255 * a);
          }
          G3.soft = g3_texture(N, N, px);
        }
        tex = square ? NULL : G3.soft;
      }
      const float *R = &g3_cam[3], *U = &g3_cam[6];
      float F[3] = { R[1] * U[2] - R[2] * U[1], R[2] * U[0] - R[0] * U[2], R[0] * U[1] - R[1] * U[0] };
      for (int i = 0; pm && gpu3d && i < n; i++) {   // (each: a quad facing the camera, turned by its spin; the GPU's only)
        float v[9];
        fx_get(L, arr, ff, i, v);
        float rr = v[8] * 3.14159265f / 180, cs = cosf(rr) * v[3], sn = sinf(rr) * v[3];
        float Rx[3], Ux[3];
        for (int k = 0; k < 3; k++) { Rx[k] = R[k] * cs + U[k] * sn; Ux[k] = -R[k] * sn + U[k] * cs; }
        float W[16] = { Rx[0], Rx[1], Rx[2], 0, F[0], F[1], F[2], 0, -Ux[0], -Ux[1], -Ux[2], 0, v[0], v[1], v[2], 1 };
        float tint[4] = { v[4] / 255.f, v[5] / 255.f, v[6] / 255.f, v[7] / 255.f };
        G3Item *gi = g3_add(G, pm, W, tint, tex);
        if (gi) {
          float dx = v[0] - g3_cam[0], dy = v[1] - g3_cam[1], dz = v[2] - g3_cam[2];
          gi->part = add ? 2 : 1; gi->noshadow = true; gi->depth = dx * dx + dy * dy + dz * dz;
        }
      }
    }
    lua_settop(L, pc);
  }
  lua_pop(L, 1);
  if (cm & CM(CM_BILLBOARD)) lua_getfield(L, c, "billboard"); else lua_pushnil(L);   // billboard = { "/assets/x.png", w = 1, h = 1, color =, axis = "y" }: a picture facing the camera
  if (lua_istable(L, -1) || lua_type(L, -1) == LUA_TSTRING) {
    int b = lua_gettop(L);
    const char *file = NULL;
    float bw = 1, bh = 1, tint[4] = { 1, 1, 1, 1 };
    bool ay = false;
    if (lua_type(L, b) == LUA_TSTRING) file = lua_tostring(L, b);
    else {
      lua_rawgeti(L, b, 1); file = lua_tostring(L, -1); lua_pop(L, 1);
      bw = (float)fnum(L, b, "w", 1); bh = (float)fnum(L, b, "h", 1);
      rgb_read(L, b, "color", tint, 1, 1, 1);
      lua_getfield(L, b, "axis"); ay = lua_type(L, -1) == LUA_TSTRING && !SDL_strcmp(lua_tostring(L, -1), "y"); lua_pop(L, 1);
    }
    float P[3] = { M[12], M[13], M[14] }, R[3], U[3], F[3];   // (its place; right, up, toward the camera: an upright one turns about y only)
    float sx = sqrtf(M[0] * M[0] + M[1] * M[1] + M[2] * M[2]), sy = sqrtf(M[4] * M[4] + M[5] * M[5] + M[6] * M[6]);
    if (ay) {
      U[0] = 0; U[1] = 1; U[2] = 0;
      F[0] = g3_cam[0] - P[0]; F[1] = 0; F[2] = g3_cam[2] - P[2];
      float l = sqrtf(F[0] * F[0] + F[2] * F[2]);
      if (l < 1e-6f) { F[0] = 0; F[2] = 1; } else { F[0] /= l; F[2] /= l; }
      R[0] = F[2]; R[1] = 0; R[2] = -F[0];         // (up x toward: right)
    } else {
      SDL_memcpy(R, &g3_cam[3], sizeof R); SDL_memcpy(U, &g3_cam[6], sizeof U);
      F[0] = R[1] * U[2] - R[2] * U[1]; F[1] = R[2] * U[0] - R[0] * U[2]; F[2] = R[0] * U[1] - R[1] * U[0];
    }
    float W[16] = { R[0] * bw * sx, R[1] * bw * sx, R[2] * bw * sx, 0, F[0], F[1], F[2], 0,   // ("plane": x across, its face +y, z down the picture)
                    -U[0] * bh * sy, -U[1] * bh * sy, -U[2] * bh * sy, 0, P[0], P[1], P[2], 1 };
    Mesh3D *pm = mesh3d_get(V, "plane");
    Tex *it = file ? tex_get(V, file) : NULL;
    static Tex3D bover;
    const Tex3D *tx = NULL;
    bool waiting = it && it->loading && !it->tex;    // (being read: its placeholder, or not drawn yet)
    if (waiting && g_ph.texture == 1) { static Tex chk; SDL_strlcpy(chk.file, "placeholder:checker", sizeof chk.file); chk.w = chk.h = 64;
                                        bover = (Tex3D){ 64, 64, (unsigned char *)ph_checker_px() }; tx = &bover; it = &chk; waiting = false; }
    else if (waiting && g_ph.texture == 2) {
      g_tex_sync = true; Tex *ph = tex_get(V, g_ph.texture_file); g_tex_sync = false;
      if (ph && tex_pixels(ph)) { it = ph; bover = (Tex3D){ ph->w, ph->h, ph->px }; tx = &bover; waiting = false; }
    } else if (it && tex_pixels(it)) { bover = (Tex3D){ it->w, it->h, it->px }; tx = &bover; } else it = NULL;
    if (waiting) pm = NULL;
    G3Item *gi = pm ? g3_add(G, pm, W, tint, it && gpu3d ? g3_file_texture(it->file, tx) : NULL) : NULL;
    if (gi && tx) { gi->cpu_tex = *tx; gi->has_cpu_tex = true; }
    if (gi) gi->noshadow = true;                   // (a picture's shadow would be its whole quad: none, till shadows are alpha tested)
    if (gi && V->selected[0] && pick3d.on) {
      lua_getfield(L, node, "path");
      gi->outline = lua_tostring(L, -1) && sel_covers(V, lua_tostring(L, -1));
      lua_pop(L, 1);
    }
    if (pm) pick3d_record(L, node, c, pm, W, false);
    g_r3_nodes++;
  }
  lua_pop(L, 1);
  if (cm & CM(CM_MESH)) lua_getfield(L, c, "mesh"); else lua_pushnil(L);
  if (lua_istable(L, -1) || lua_type(L, -1) == LUA_TSTRING) {
    int t = lua_gettop(L);
    Row *mr = row_of(L, t);                        // (a typed one, columns.h: its fields read straight from its row)
    unsigned mf = ~0u;                             // (what its table has: impostor 1, lod 2, lods 4, color 8, wire 16, texture 32)
    if (lua_istable(L, t)) {
      mf = mr ? (row_has(mr, MESH_IMPOSTOR) ? 1 : 0) | (row_has(mr, MESH_LOD) ? 2 : 0) | (row_has(mr, MESH_COLOR) ? 8 : 0) |
                (row_has(mr, MESH_WIRE) ? 16 : 0) | (row_has(mr, MESH_TEXTURE) ? 32 : 0) : 0;   // (and its own keys: lods, an impostor = false)
      lua_pushnil(L);
      while (lua_next(L, t)) {
        if (lua_type(L, -2) == LUA_TSTRING) {
          const char *k = lua_tostring(L, -2);
          mf |= !strcmp(k, "impostor") ? 1 : !strcmp(k, "lod") ? 2 : !strcmp(k, "lods") ? 4 : !strcmp(k, "color") ? 8 : !strcmp(k, "wire") ? 16 : !strcmp(k, "texture") ? 32 : 0;
        }
        lua_pop(L, 1);
      }
    }
    const char *name = NULL;
    if (mr) name = row_str(mr, MESH_NAME);
    else if (lua_type(L, t) == LUA_TSTRING) name = lua_tostring(L, t);
    else { lua_rawgeti(L, t, 1); name = lua_tostring(L, -1); lua_pop(L, 1); }
    Mesh3D *m;
    if (mr && mr->cache_ver == mr->ver && mr->cache_u == mesh3d_epoch && mr->cache_p) {   // (its model as found last: looked up once a frame a model, not a node)
      m = mr->cache_p;
      if (m->seen != g_fx_frame) { m = mesh3d_get(V, name); if (m) m->seen = g_fx_frame; mr->cache_p = m; }
      else g_mesh3d_loading = false;
    } else {
      m = mesh3d_get(V, name);
      if (mr) { mr->cache_p = m; mr->cache_ver = mr->ver; mr->cache_u = mesh3d_epoch; }
      if (m) m->seen = g_fx_frame;
    }
    if (!m && g_mesh3d_loading && g_ph.model) {   // being read (jobs.h): its placeholder (/config placeholders.model): a grey box
      Mesh3D *pm = g_ph.model == 2 ? mesh3d_get_ex(V, g_ph.model_file, true) : mesh3d_get(V, "cube");   //  on its origin, or the game's
      if (pm) {
        float B[16], PM[16];
        if (g_ph.model == 2) SDL_memcpy(PM, M, sizeof PM);
        else { m4_trs(0, 0.5f, 0, 0, 0, 0, 1, 1, 1, B); m4_mul(M, B, PM); }
        static const float grey[4] = { 0.62f, 0.62f, 0.66f, 1 };
        G3Item *gi = g3_add(G, pm, PM, grey, NULL);
        if (gi) gi->noshadow = true;
        pick3d_record(L, node, c, pm, PM, false);
      }
    }
    Mesh3D *base_m = m;
    int lvl = 0;
    if (m && !m->lines) {                          // impostor = { from, axes, views, blend, cell, frames }: far, a picture (§35)
      int ip = 0, ipt = LUA_TNIL;                  //  (its own; else /config lod.impostor's, the last level of detail)
      bool lod_off = false;
      Row *ir = mr ? row_kid(mr, MESH_IMPOSTOR) : NULL;   // (its impostor's row)
      if (mr) {
        lod_off = row_has(mr, MESH_LOD) && row_num(mr, MESH_LOD, 1) == 0;
        if (ir) { lua_pushnil(L); ipt = LUA_TTABLE; }
        else { lua_pushstring(L, "impostor"); lua_rawget(L, t); ipt = lua_type(L, -1); }   // (impostor = false: kept as it is, in the table)
        ip = lua_gettop(L);
      } else if (lua_istable(L, t)) {
        if (mf & 2) { lua_getfield(L, t, "lod"); lod_off = lua_type(L, -1) == LUA_TBOOLEAN && !lua_toboolean(L, -1); lua_pop(L, 1); }
        if (mf & 1) lua_getfield(L, t, "impostor"); else lua_pushnil(L);
        ipt = lua_type(L, -1); ip = lua_gettop(L);
      } else { lua_pushnil(L); ip = lua_gettop(L); }
      bool own = ipt == LUA_TTABLE;
      bool by_lod = !own && ipt != LUA_TBOOLEAN && !lod_off && g3_lod.on && g3_lod.imp_from > 0;
      float from = own ? (ir ? (float)row_num(ir, IMP_FROM, 40) : (float)fnum(L, ip, "from", 40)) : g3_lod.imp_from;
      float dx = M[12] - g3_cam[0], dy = M[13] - g3_cam[1], dz = M[14] - g3_cam[2], dist = sqrtf(dx * dx + dy * dy + dz * dz);
      if (by_lod) {                                // (the last level: things small against how far they are, not a ground plane)
        float sc = sqrtf(M[0] * M[0] + M[1] * M[1] + M[2] * M[2]);
        float ex = m->bmax[0] - m->bmin[0], ey = m->bmax[1] - m->bmin[1], ez = m->bmax[2] - m->bmin[2];
        if (sqrtf(ex * ex + ey * ey + ez * ez) / 2 * sc > from * 0.25f) by_lod = false;
      }
      if ((own || by_lod) && dist > from) {
        int axes, views, blend, cell, frames;
        if (own && ir) {
          const char *ax = row_str(ir, IMP_AXES);
          axes = ax && !strcmp(ax, "xyz") ? 3 : ax && !strcmp(ax, "xy") ? 2 : 1;
          views = (int)row_num(ir, IMP_VIEWS, 8); blend = (int)row_num(ir, IMP_BLEND, axes == 1 ? 2 : 4); cell = (int)row_num(ir, IMP_CELL, 128);
          frames = (int)row_num(ir, IMP_FRAMES, 8);
          imp_debug = row_num(ir, IMP_DEBUG, 0) != 0;
        } else if (own) {
          lua_getfield(L, ip, "axes");
          const char *ax = lua_tostring(L, -1);
          axes = ax && !strcmp(ax, "xyz") ? 3 : ax && !strcmp(ax, "xy") ? 2 : 1;
          lua_pop(L, 1);
          views = (int)fnum(L, ip, "views", 8); blend = (int)fnum(L, ip, "blend", axes == 1 ? 2 : 4); cell = (int)fnum(L, ip, "cell", 128);
          frames = (int)fnum(L, ip, "frames", 8);
          lua_getfield(L, ip, "debug");
          imp_debug = lua_toboolean(L, -1);        // (debug = true: tinted red, to see which ones are pictures)
          lua_pop(L, 1);
        } else {
          axes = g3_lod.imp_axes; views = g3_lod.imp_views; blend = g3_lod.imp_blend; cell = g3_lod.imp_cell; frames = g3_lod.imp_frames;
          imp_debug = g3_lod.debug;                // (lod.debug: the pictures tinted too)
        }
        int pv = 4; while (pv < views && pv < 64) pv *= 2;   // (a power of two, 4..64)
        int pc = cell <= 64 ? 64 : cell <= 128 ? 128 : 256;
        int clip = -1, frame = 0;                  // (animated: its animator's clip, `frames` pictures of it a view; 0: the rest pose)
        float at = 0;
        bool loop = true;
        if (frames > 0 && m->nclips && (m->njoints || m->nmorphs) && (cm & CM(CM_ANIMATOR))) {
          lua_getfield(L, c, "animator");
          if (lua_istable(L, -1)) {
            int an = lua_gettop(L);
            lua_getfield(L, an, "clip");
            clip = lua_type(L, -1) == LUA_TNUMBER ? (int)lua_tointeger(L, -1) - 1 : mesh3d_clip(m, lua_tostring(L, -1));
            lua_pop(L, 1);
            lua_getfield(L, an, "loop"); loop = lua_isnil(L, -1) || lua_toboolean(L, -1); lua_pop(L, 1);
            at = (float)fnum(L, an, "t", 0);
          }
          lua_pop(L, 1);
        }
        if (clip < 0 || clip >= m->nclips) { clip = -1; frames = 0; }
        else {
          frames = SDL_clamp(frames, 1, 32);
          float dur = m->clips[clip].duration;
          float u = dur > 1e-6f ? at / dur : 0;
          u = loop ? u - SDL_floorf(u) : SDL_clamp(u, 0, 0.9999f);
          frame = SDL_clamp((int)(u * frames), 0, frames - 1);
        }
        Impostor *im = imp_get(m, name, axes, pv, pc, clip, frames);
        if (!im) im = imp_ready(m, name, axes);    // (its pictures being made: another set of them meanwhile, if there's one)
        if (im) {
          float band = SDL_max(2.f, from * 0.05f);
          float a = SDL_clamp((dist - from) / band, 0, 1);
          const char *ipath = NULL;                // (its path: the outline's, when something's selected)
          if (V->selected[0] && pick3d.on) { lua_getfield(L, node, "path"); ipath = lua_tostring(L, -1); lua_pop(L, 1); }   // (kept alive by its node)
          imp_draw(V, G, ipath, im, M, SDL_clamp(blend, 1, 4), a, im->frames ? SDL_min(frame, im->frames - 1) : 0);
          if (a >= 1) {                            // (past the fade: the picture alone; picked as its mesh)
            if (Lt->shadows) {                     // (its shadow: a simple mesh where it stands, the sun's pass alone)
              Mesh3D *sm = mesh3d_lod(m, 3);
              static const float one[4] = { 1, 1, 1, 1 };
              G3Item *si = g3_add(G, sm ? sm : m, M, one, NULL);
              if (si) si->shadow_only = true;
            }
            pick3d_record(L, node, c, m, M, false);
            g_r3_nodes++;
            m = NULL;
          }
        }
        imp_debug = false;
      }
      lua_pop(L, 1);
    }
    bool simpler = false;                          // (a simpler mesh drawn: lod.debug tints it)
    if (m && g3_lod.on) {                          // its level of detail: by its distance from the camera (/config lod)
      bool off = false;
      if (mr) off = row_has(mr, MESH_LOD) && row_num(mr, MESH_LOD, 1) == 0;
      else if (lua_istable(L, t) && (mf & 2)) { lua_getfield(L, t, "lod"); off = lua_type(L, -1) == LUA_TBOOLEAN && !lua_toboolean(L, -1); lua_pop(L, 1); }
      if (!off) {
        float dx = M[12] - g3_cam[0], dy = M[13] - g3_cam[1], dz = M[14] - g3_cam[2], dist = sqrtf(dx * dx + dy * dy + dz * dz);
        for (int k = 0; k < g3_lod.n; k++) if (dist > g3_lod.d[k]) lvl = k + 1;
        if (g3_lod.cull > 0 && dist > g3_lod.cull) m = NULL;   // (too far: not drawn)
        else if (lvl > 0) {
          Mesh3D *lm = NULL;
          if (lua_istable(L, t) && (mf & 4)) {     // (its own: lods = { "x_lod1.glb", "x_lod2.glb" }: the nearest one there is)
            lua_getfield(L, t, "lods");
            if (lua_istable(L, -1)) for (int k = SDL_min(lvl, (int)objlen(L, -1)); k >= 1 && !lm; k--) {
              lua_rawgeti(L, -1, k);
              if (lua_type(L, -1) == LUA_TSTRING) lm = mesh3d_get(V, lua_tostring(L, -1));
              lua_pop(L, 1);
            }
            lua_pop(L, 1);
          }
          if (!lm && g3_lod.autos) lm = mesh3d_lod(m, lvl);   // (else made for it)
          if (lm && lm != m) { m = lm; simpler = true; }
        }
      }
      lua_getfield(L, node, "_lod");               // (w:lod(n), a system's: as last drawn; written when it changes)
      bool same = lua_tointeger(L, -1) == lvl && !lua_isnil(L, -1);
      lua_pop(L, 1);
      if (!same) { lua_pushinteger(L, lvl); lua_setfield(L, node, "_lod"); }
    }
    if (m && (m->njoints || m->nmorphs) && (cm & CM(CM_ANIMATOR))) {   // animator = { clip = "walk" | n, t = seconds, loop = true, morphs = { mouthO = 1 } }: posed (phase 5)
      lua_getfield(L, c, "animator");
      if (lua_istable(L, -1)) {
        int an = lua_gettop(L);
        lua_getfield(L, an, "clip");
        int clip = lua_type(L, -1) == LUA_TNUMBER ? (int)lua_tointeger(L, -1) - 1 : mesh3d_clip(m, lua_tostring(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, an, "loop");
        bool loop = lua_isnil(L, -1) || lua_toboolean(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, node, "path");
        char key[300];
        SDL_snprintf(key, sizeof key, "node:%s#%d", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?", lvl);   // (each level its own pose)
        lua_pop(L, 1);
        float set[256];                            // morphs = { name = weight }: the game's, over the clip's
        bool any = false;
        lua_getfield(L, an, "morphs");
        if (lua_istable(L, -1) && m->nmorphs) {
          for (int k = 0; k < 256; k++) set[k] = NAN;
          lua_pushnil(L);
          while (lua_next(L, -2)) {
            int k = lua_type(L, -2) == LUA_TSTRING ? mesh3d_morph_index(m, lua_tostring(L, -2)) : -1;
            if (k >= 0 && k < 256 && lua_isnumber(L, -1)) { set[k] = (float)lua_tonumber(L, -1); any = true; }
            lua_pop(L, 1);
          }
        }
        lua_pop(L, 1);
        lua_getfield(L, an, "blend");              // blend = { clip = "Run", t = s, w = 0..1, loop = true }: a second clip over it
        if (lua_istable(L, -1)) {
          int bt = lua_gettop(L);
          lua_getfield(L, bt, "clip");
          pose_blend.clip = lua_type(L, -1) == LUA_TNUMBER ? (int)lua_tointeger(L, -1) - 1 : mesh3d_clip(m, lua_tostring(L, -1));
          lua_pop(L, 1);
          lua_getfield(L, bt, "loop");
          pose_blend.loop = lua_isnil(L, -1) || lua_toboolean(L, -1);
          lua_pop(L, 1);
          pose_blend.t = (float)fnum(L, bt, "t", 0);
          pose_blend.w = pose_blend.clip >= 0 ? (float)SDL_clamp(fnum(L, bt, "w", 0), 0, 1) : 0;
        }
        lua_pop(L, 1);
        pose3d_gpu = gpu3d && G3.skin_pipe;      // (the GPU's picture: skinned there, its matrices alone here)
        Mesh3D *posed = pose3d_get(key, m, clip, (float)fnum(L, an, "t", 0), loop, any ? set : NULL);
        pose3d_gpu = false;
        pose_blend.w = 0;
        if (posed) m = posed;
      }
      lua_pop(L, 1);
    }
    if (m) {
      float tint[4] = { 1, 1, 1, 1 };
      const Tex3D *tx = NULL;
      static Tex3D over;
      Tex *it = NULL;
      bool wire = false;
      if (mr) {                                    // (a typed one: its row's colour (0..255, alpha 255), wire; its texture's name)
        Row *cr = row_kid(mr, MESH_COLOR);
        for (int k = 0; cr && k < 4; k++) tint[k] = (Uint8)row_num(cr, k, row_num(cr, 4 + k, 255)) / 255.f;   // (as read_color: [k], else its name, else 255)
        wire = row_num(mr, MESH_WIRE, 0) != 0;
        if (row_has(mr, MESH_TEXTURE)) lua_pushstring(L, row_str(mr, MESH_TEXTURE)); else lua_pushnil(L);
      } else if (lua_istable(L, t)) {
        if (mf & 8) rgb_read(L, t, "color", tint, 1, 1, 1);
        if (mf & 16) { lua_getfield(L, t, "wire"); wire = lua_toboolean(L, -1); lua_pop(L, 1); }   // (wireframe: its edges; the GPU's, the CPU draws it solid)
        if (mf & 32) lua_getfield(L, t, "texture"); else lua_pushnil(L);
      }
      if (mr || lua_istable(L, t)) {               // (its texture = "...", in place of its own)
        if (lua_type(L, -1) == LUA_TSTRING) {
          it = tex_get(V, lua_tostring(L, -1));
          if (it && it->loading && !it->tex && g_ph.texture) {   // (being read: its placeholder, /config placeholders.texture)
            Tex *ph = g_ph.texture == 2 ? (g_tex_sync = true, tex_get(V, g_ph.texture_file)) : NULL;
            g_tex_sync = false;
            if (ph && tex_pixels(ph)) { it = ph; over = (Tex3D){ ph->w, ph->h, ph->px }; tx = &over; }
            else if (g_ph.texture == 1) { static Tex chk; SDL_strlcpy(chk.file, "placeholder:checker", sizeof chk.file); chk.w = chk.h = 64;
                                          over = (Tex3D){ 64, 64, (unsigned char *)ph_checker_px() }; tx = &over; it = &chk; }
            else it = NULL;
          } else if (it && tex_pixels(it)) { over = (Tex3D){ it->w, it->h, it->px }; tx = &over; } else it = NULL;
        }
        lua_pop(L, 1);
      }
      if (g3_lod.on && g3_lod.debug && simpler) {  // (/config lod.debug: each level its colour, where a simpler mesh is drawn)
        static const float LC[5][3] = { { 1, 1, 1 }, { 0.35f, 1, 0.35f }, { 1, 0.9f, 0.2f }, { 1, 0.5f, 0.15f }, { 1, 0.25f, 0.25f } };
        for (int k = 0; k < 3; k++) tint[k] *= LC[SDL_min(lvl, 4)][k];
        if (gpu3d) tint[3] += 2;                   // (painted over its texture's grey: mesh.vert; a red one's orange still shows)
      }
      G3Item *gi = g3_add(G, m, M, tint, it && gpu3d ? g3_file_texture(it->file, tx) : NULL);   // (drawn when the walk is done: the sun's depth first)
      if (gi && g3_lod.on && g3_lod.shadow > 0 && g3_lod.autos && (m->gpu_mats ? gpu3d && G3.skin_pipe : !m->posed) && base_m) {   // (its shadow: simpler still; a GPU-skinned one's too)
        Mesh3D *sm = mesh3d_lod(base_m, lvl + g3_lod.shadow);
        if (sm != m) gi->shadow_m = sm;
      }
      if (gi && V->selected[0] && pick3d.on) {     // (a selected node, or one under it: outlined; every one selected)
        lua_getfield(L, node, "path");
        const char *np = lua_tostring(L, -1);
        gi->outline = np && sel_covers(V, np);
        lua_pop(L, 1);
      }
      pick3d_record(L, node, c, m, M, false);   // (its mesh: picked by a ray, unless it has a bounds3d)
      if (gi && tx) { gi->cpu_tex = *tx; gi->has_cpu_tex = true; }
      if (gi) gi->wire = wire;
      g_r3_nodes++;
    }
  }
  lua_pop(L, 1);
  if (cm & CM(CM_FOLIAGE3D)) draw3d_foliage(V, G, c, M);   // (its scatter, when it has one: copies of meshes over an area)
  if (cm & CM(CM_LANDSCAPE3D)) draw3d_landscape(V, G, node, c, M);   // (its landscape, when it has one: a height field)
  g_cm = cm;                                       // (its own again: a scatter, a landscape may have drawn others)
  pick3d_record(L, node, c, NULL, M, true);        // (a bounds3d: its shape, mesh or none)
  lua_settop(L, top);
  return true;
}
static bool g_retain = true;                       // (REPLAY_RETAIN=0: walked every frame, as before)
static double g_walk3d_ms[2];                      // (--prof: the 3D cameras' time reading the world: [0] walked, [1] from kept lists)
#include "retain3d.h"                              // (a camera's draw list kept: the nodes that didn't change, from C alone)
// a 3D node and its subtree (a camera's walk; the kept list made as it goes: retain3d.h)
static void draw3d_node(Viewer *V, R3Target *T, G3View *G, int node, const float parent[16], const float vp[16], const R3Light *Lt, int depth) {
  lua_State *L = V->L;
  if (depth > 32 || !lua_checkstack(L, 12)) return;
  node = absidx(L, node);
  float M[16];
  int ei = ret_record(V, node, depth);             // (recording: its entry; -1 not)
  bool shown = draw3d_self(V, T, G, node, parent, M, vp, Lt);
  if (!shown) { ret_record_hidden(ei); return; }   // (hidden: its subtree not walked: the list made again when it shows)
  int top = lua_gettop(L);
  lua_getfield(L, node, "_kids");                  // (its sorted children, as the camera's w:children made them this frame:
  if (!lua_istable(L, -1)) { lua_pop(L, 1); world_call(V, "children", node, NULL); }   // read, not copied: no call, no table a node)
  if (lua_istable(L, -1)) {
    int kids = lua_gettop(L), n = (int)objlen(L, kids);
    for (int i = 1; i <= n; i++) { lua_rawgeti(L, kids, i); draw3d_node(V, T, G, -1, M, vp, Lt, depth + 1); lua_pop(L, 1); }
  }
  lua_settop(L, top);
}
static void draw_camera3d(Viewer *V, int node, int t, Mat M) {
  lua_State *L = V->L;
  g_mesh3d_viewer = V;
  if (!lua_istable(L, t)) return;
  node = absidx(L, node); t = absidx(L, t);
  float res = (float)fnum(L, t, "res", 1);
  float w = (float)fnum(L, t, "w", 320), h = (float)fnum(L, t, "h", 180);
  int pw = (int)(w * res), ph = (int)(h * res);
  if (pw < 1 || ph < 1 || pw > 2048 || ph > 2048) return;
  lua_getfield(L, node, "path");
  const char *path = lua_tostring(L, -1);
  char key[256];
  SDL_strlcpy(key, path ? path : "?", sizeof key);
  lua_pop(L, 1);
  Cam3D *cam = NULL, *old = &cams3d[0];            // (its picture: kept a camera, by path)
  for (int i = 0; i < (int)SDL_arraysize(cams3d) && !cam; i++) if (!strcmp(cams3d[i].path, key)) cam = &cams3d[i];
  if (!cam) {
    for (int i = 0; i < (int)SDL_arraysize(cams3d); i++) if (cams3d[i].used < old->used) old = &cams3d[i];
    cam = old;
    if (cam->tex) SDL_DestroyTexture(cam->tex);
    SDL_free(cam->t.rgba); SDL_free(cam->t.depth);
    if (cam->g.col || cam->g.items) g3_view_free(&cam->g);
    outline3d_free(cam);
    SDL_free(cam->p3);
    ret_free(L, cam->ret);
    SDL_zerop(cam);
    SDL_strlcpy(cam->path, key, sizeof cam->path);
  }
  cam->used = SDL_GetTicks() + 1;
  float clear[4];
  rgb_read(L, t, "clear", clear, 40 / 255.f, 44 / 255.f, 52 / 255.f);
  unsigned char cl[4] = { (unsigned char)(clear[0] * 255), (unsigned char)(clear[1] * 255), (unsigned char)(clear[2] * 255), (unsigned char)(clear[3] * 255) };
  g3_release_views = cams3d_release;
  cam->gpu = !fbool(L, t, "cpu") && g3_init() && g3_view_size(&cam->g, V->ren, pw, ph);   // (cpu = true: the CPU draws it anyway)
  if (!cam->gpu && !r3_begin(&cam->t, pw, ph, cl)) return;
  float eye[3], at[3], up[3], view[16], proj[16], vp[16];
  v3_read(L, t, "eye", eye, 0, 2, 6);
  v3_read(L, t, "at", at, 0, 0, 0);
  v3_read(L, t, "up", up, 0, 1, 0);
  SDL_memcpy(cam->geye, eye, sizeof eye); SDL_memcpy(cam->gat, at, sizeof at);
  if (!V->standalone) fly3d_apply(cam, (int)(cam - cams3d), eye, at, up);   // (the editor's fly camera: its own eye)
  m4_look_at(eye, at, up, view);
  g3_cam_set(eye, view);
  SDL_zero(g3_lod);                                // (its levels of detail: /config lod, boot.lua viewer_lod)
  lua_getglobal(L, "viewer_lod");
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  if (lua_pcall(L, 1, 6, 0) == 0) {
    if (lua_istable(L, -6)) {
      g3_lod.on = true;
      for (int k = 1; k <= 8; k++) { lua_rawgeti(L, -6, k); if (lua_isnumber(L, -1)) g3_lod.d[g3_lod.n++] = (float)lua_tonumber(L, -1); lua_pop(L, 1); }
      g3_lod.cull = (float)lua_tonumber(L, -5); g3_lod.shadow = (int)lua_tointeger(L, -4);
      g3_lod.autos = lua_toboolean(L, -3); g3_lod.debug = lua_toboolean(L, -2);
      if (lua_istable(L, -1)) {                    // (lod.impostor: the last level, a picture: its settings)
        int it = lua_gettop(L);
        g3_lod.imp_from = (float)fnum(L, it, "from", 0);
        lua_getfield(L, it, "axes");
        const char *ax = lua_tostring(L, -1);
        g3_lod.imp_axes = ax && !strcmp(ax, "xyz") ? 3 : ax && !strcmp(ax, "y") ? 1 : 2;
        lua_pop(L, 1);
        g3_lod.imp_views = (int)fnum(L, it, "views", 8); g3_lod.imp_blend = (int)fnum(L, it, "blend", 2);
        g3_lod.imp_cell = (int)fnum(L, it, "cell", 128); g3_lod.imp_frames = (int)fnum(L, it, "frames", 8);
      }
    }
    lua_pop(L, 6);
  } else lua_pop(L, 1);
  m4_perspective((float)fnum(L, t, "fov", 60), (float)pw / ph, (float)fnum(L, t, "near", 0.1), (float)fnum(L, t, "far", 100), proj);
  m4_mul(proj, view, vp);
  R3Light Lt;
  SDL_zero(Lt);
  float amb[4], sc[4];
  rgb_read(L, t, "ambient", amb, 0.35f, 0.35f, 0.4f);
  SDL_memcpy(Lt.ambient, amb, sizeof Lt.ambient);
  Lt.sun_dir[0] = -0.4f; Lt.sun_dir[1] = -1; Lt.sun_dir[2] = -0.3f;
  sc[0] = sc[1] = sc[2] = 0.85f;
  lua_getfield(L, t, "sun");
  if (lua_istable(L, -1)) {
    int st = lua_gettop(L);
    v3_read(L, st, "dir", Lt.sun_dir, -0.4f, -1, -0.3f);
    rgb_read(L, st, "color", sc, 0.85f, 0.85f, 0.85f);
  }
  lua_pop(L, 1);
  v3_norm(Lt.sun_dir);
  SDL_memcpy(Lt.sun_col, sc, sizeof Lt.sun_col);
  float shadow_area = 0;                           // shadows = true | { size = 1024 (texels), area = m round `at` (else: all of it) }
  lua_getfield(L, t, "shadows");
  if (lua_toboolean(L, -1)) {
    Lt.shadows = true; Lt.shadow_size = 1024;
    if (lua_istable(L, -1)) {
      int st = lua_gettop(L);
      Lt.shadow_size = SDL_clamp((int)fnum(L, st, "size", 1024), 64, 4096);
      shadow_area = (float)fnum(L, st, "area", 0);
    }
  }
  lua_pop(L, 1);
  float I[16];
  m4_identity(I);
  if (world_call(V, "children", node, NULL) && lua_istable(L, -1)) {   // (its 3D nodes: its subtree)
    int kids = lua_gettop(L), n = (int)objlen(L, kids);
    gpu3d = cam->gpu;
    pick3d.on = true; pick3d.cam = cam; pick3d.M = M; pick3d.w = w; pick3d.h = h; SDL_memcpy(pick3d.vp, vp, sizeof pick3d.vp);
    cam->np3 = 0; SDL_memcpy(cam->pvp, vp, sizeof cam->pvp); cam->pM = M; cam->pw2 = w; cam->ph2 = h;
    pick3d_hook = pick3d_at;
    g_3d_walked = true;
    static int retain_env = -1;                    // (REPLAY_RETAIN=0: walked every frame, as before: to compare)
    if (retain_env < 0) { const char *e = SDL_getenv("REPLAY_RETAIN"); retain_env = !(e && e[0] == '0'); g_retain = retain_env; }
    RetList *rl = cam->ret;                        // (its list, kept while nothing it holds changed: retain3d.h)
    lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
    lua_getfield(L, -1, "_gen"); lua_Integer gen = lua_tointeger(L, -1); lua_pop(L, 1);
    lua_getfield(L, -1, "_cgen"); lua_Integer cgen = lua_tointeger(L, -1); lua_pop(L, 1);
    const void *wp = lua_topointer(L, -1), *cp = lua_topointer(L, node);
    lua_pop(L, 1);
    bool kept = g_retain && rl && rl->ok && rl->cgen == cgen && rl->world == wp && rl->camnode == cp;
    if (kept && rl->gen != gen) kept = ret_patch(V, rl, node, gen);   // (nodes came and went: their parents' part made again)
    Uint64 wt0 = SDL_GetTicksNS();
    if (kept) ret_draw(V, rl, &cam->t, &cam->g, vp, &Lt);
    else {                                         // (walked, the list made as it goes)
      if (g_retain && !rl) rl = cam->ret = SDL_calloc(1, sizeof(RetList));
      if (rl) ret_clear(L, rl);
      g_retrec = g_retain ? rl : NULL;
      for (int i = 1; i <= n; i++) { lua_rawgeti(L, kids, i); draw3d_node(V, &cam->t, &cam->g, -1, I, vp, &Lt, 0); lua_pop(L, 1); }
      if (g_retrec) { rl->ok = true; rl->gen = gen; rl->cgen = cgen; rl->world = wp; rl->camnode = cp; if (rl->has2d) g_3d_has2d = true; }
      g_retrec = NULL;
    }
    g_walk3d_ms[kept] += (SDL_GetTicksNS() - wt0) / 1e6;
  }
  lua_pop(L, 1);
  pick3d.on = false;
  bool outlined = outline3d_build(cam, V->ren, &cam->g, vp, pw, ph);   // (the selected ones: before the list is drawn and emptied)
  if (cam->gpu && g3_grid) {                       // the ground grid (y = 0): lines, depth tested, under what stands on it; round where it looks
    Mesh3D *gm = mesh3d_get(V, "grid"), *ga = mesh3d_get(V, "gridaxis");
    float cx = SDL_floorf(at[0] / 5 + 0.5f) * 5, cz = SDL_floorf(at[2] / 5 + 0.5f) * 5, G[16];   // (by 5 m: the brighter lines stay put)
    static const float white[4] = { 0.85f, 0.85f, 0.85f, 1 }, red[4] = { 1, 0.3f, 0.3f, 1 }, blue[4] = { 0.35f, 0.5f, 1, 1 };
    if (gm) { m4_trs(cx, 0.003f, cz, 0, 0, 0, 1, 1, 1, G); g3_add(&cam->g, gm, G, white, NULL); }
    if (ga && fabsf(cz) < 20) { m4_trs(cx, 0.004f, 0, 0, 0, 0, 1, 1, 1, G); g3_add(&cam->g, ga, G, red, NULL); }   // (x's axis: red)
    if (ga && fabsf(cx) < 20) { m4_trs(0, 0.004f, cz, 0, -SDL_PI_F / 2, 0, 1, 1, 1, G); g3_add(&cam->g, ga, G, blue, NULL); }   // (z's: blue)
  }
  if (cam->gpu && ov.enabled) {                    // dd's 3D lines (overlay.h DD_LINE3): one line mesh, made again when they change
    static Mesh3D dd3;
    static unsigned gen = 0;
    int n = 0;
    for (int i = 0; i < ov.ncmds; i++) n += ov.cmds[i].type == DD_LINE3;
    if (gen != ov.gen + 1u) {
      gen = ov.gen + 1u;
      mesh3d_free(&dd3);
      SDL_strlcpy(dd3.file, "builtin:dd3", sizeof dd3.file);
      if (n && mesh3d_alloc(&dd3, n * 2, n * 2)) {
        int v = 0;
        for (int i = 0; i < ov.ncmds; i++) {
          const DDCmd *c = &ov.cmds[i];
          if (c->type != DD_LINE3) continue;
          for (int e = 0; e < 2; e++, v++) {
            SDL_memcpy(&dd3.pos[v * 3], &c->v[e * 3], sizeof(float) * 3);
            dd3.nrm[v * 3 + 1] = 1;
            SDL_memcpy(&dd3.col[v * 4], c->col, 4);
            dd3.idx[v] = (unsigned)v;
          }
        }
        dd3.lines = true; dd3.ok = true;
        mesh3d_one_part(&dd3); mesh3d_bounds(&dd3);
      }
      dd3.version++;
    }
    static const float I[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }, white[4] = { 1, 1, 1, 1 };
    if (n && dd3.nv) g3_add(&cam->g, &dd3, I, white, NULL);
  }
  if (Lt.shadows) s3_sun_fit(&cam->g, &Lt, at, shadow_area);
  SDL_Texture *pic = NULL;
  if (cam->gpu) {
    SDL_memcpy(g3_eye, eye, sizeof g3_eye); g3_time = (float)(SDL_GetTicks() % 3600000) / 1000.f;
    if (!g3_render(&cam->g, cl, vp, &Lt)) return;
    cam->read = false;
    pic = cam->g.wrap;
  } else {
  r3_render(&cam->t, &cam->g, vp, &Lt);
  if (!cam->tex || cam->tw != pw || cam->th != ph) {
    if (cam->tex) SDL_DestroyTexture(cam->tex);
    cam->tex = SDL_CreateTexture(V->ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, pw, ph);
    cam->tw = pw; cam->th = ph;
    if (cam->tex) { SDL_SetTextureBlendMode(cam->tex, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(cam->tex, SDL_SCALEMODE_NEAREST); }
  }
  if (!cam->tex) return;
  SDL_UpdateTexture(cam->tex, NULL, cam->t.rgba, pw * 4);
  pic = cam->tex;
  }
  SDL_FPoint q[4] = { xfa(M, -w / 2, -h / 2), xfa(M, w / 2, -h / 2), xfa(M, w / 2, h / 2), xfa(M, -w / 2, h / 2) };
  static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
  SDL_Vertex v[4];
  SDL_FColor fc = { 1, 1, 1, g_alpha };
  for (int i = 0; i < 4; i++) { v[i].position = q[i]; v[i].color = fc; v[i].tex_coord.x = uv[i][0]; v[i].tex_coord.y = uv[i][1]; acc_add(q[i].x, q[i].y); }
  static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
  SDL_RenderGeometry(V->ren, pic, v, 4, idx, 6);
  if (outlined && cam->otex) SDL_RenderGeometry(V->ren, cam->otex, v, 4, idx, 6);   // (the selection's outline, over it)
  cam->rect.x = SDL_min(SDL_min(q[0].x, q[1].x), SDL_min(q[2].x, q[3].x)); cam->rect.y = SDL_min(SDL_min(q[0].y, q[1].y), SDL_min(q[2].y, q[3].y));
  cam->rect.w = SDL_max(SDL_max(q[0].x, q[1].x), SDL_max(q[2].x, q[3].x)) - cam->rect.x;
  cam->rect.h = SDL_max(SDL_max(q[0].y, q[1].y), SDL_max(q[2].y, q[3].y)) - cam->rect.y;
  acc_solid = true;
}

// 3D views under lite (editor.h: host_view3d, host_model_info; plugins/modelview): lite leaves a
// hole in its picture (renderer.clear_rect), the host draws the view there, under lite's picture
// (replay.c: compose), so lite's menus and tooltips over it stay on top. Drawn again only when
// the request or the model changes; GPU or CPU, as camera3d.
typedef struct { float a[4]; unsigned char kind; } Seg3D;   // an overlay's line, in the picture's pixels: 0 wire, 1 normal, 2 bone, 3 joint (a dot)
typedef struct { bool used, drawn, outlined; EditorView3D req, last; unsigned mver, draws, read; Cam3D cam; Seg3D *segs; int nsegs, cap; int st[6]; int wire_prev[6]; } Lite3D;   // st: items, culled, triangles, draws, us (the last drawing), GPU skinning (1, 0; -1: nothing skinned)   // draws, read: the picture read back (tests) only when drawn since
static Lite3D lite3d[8];
static void lite3d_free(Lite3D *l) {
  if (l->cam.tex) SDL_DestroyTexture(l->cam.tex);
  SDL_free(l->cam.t.rgba); SDL_free(l->cam.t.depth);
  if (l->cam.g.col || l->cam.g.items) g3_view_free(&l->cam.g);
  SDL_free(l->segs);
  outline3d_free(&l->cam);
  SDL_zerop(l);
}
// the overlays (host_view3d overlay: 1 the skeleton, 2 the wireframe, 4 the normals): lines projected once a draw, in
// x-ray (no depth): drawn over the picture each frame
static bool lite3d_project(const float vp[16], const float p[3], int pw, int ph, float out[2]) {
  float x = vp[0] * p[0] + vp[4] * p[1] + vp[8] * p[2] + vp[12], y = vp[1] * p[0] + vp[5] * p[1] + vp[9] * p[2] + vp[13];
  float w = vp[3] * p[0] + vp[7] * p[1] + vp[11] * p[2] + vp[15];
  if (w < 1e-4f) return false;
  out[0] = (x / w * 0.5f + 0.5f) * pw; out[1] = (0.5f - y / w * 0.5f) * ph;
  return true;
}
static void lite3d_seg(Lite3D *l, const float vp[16], const float a[3], const float b[3], int pw, int ph, unsigned char kind) {
  float p[2], q[2];
  if (!lite3d_project(vp, a, pw, ph, p) || !lite3d_project(vp, b, pw, ph, q)) return;
  if (l->nsegs == l->cap) {
    int cap = l->cap ? l->cap * 2 : 1024;
    Seg3D *s2 = SDL_realloc(l->segs, sizeof *s2 * (size_t)cap);
    if (!s2) return;
    l->segs = s2; l->cap = cap;
  }
  Seg3D *g = &l->segs[l->nsegs++];
  g->a[0] = p[0]; g->a[1] = p[1]; g->a[2] = q[0]; g->a[3] = q[1]; g->kind = kind;
}
static void lite3d_wire(Lite3D *l, const Mesh3D *m, const float W[16], const float vp[16], int pw, int ph, unsigned char kind) {   // a copy's edges, at W
  if (m->gpu_mats) pose3d_cpu((Mesh3D *)m);       // (skinned on the GPU: its vertices posed here too)
  for (int q = 0; q + 2 < m->ni && l->nsegs < 600000; q += 3)
    for (int e = 0; e < 3; e++) {
      unsigned a = m->idx[q + e], b = m->idx[q + (e + 1) % 3];
      if (a >= (unsigned)m->nv || b >= (unsigned)m->nv) continue;
      float A[3], B[3];
      for (int r = 0; r < 3; r++) {
        A[r] = W[r] * m->pos[a * 3] + W[4 + r] * m->pos[a * 3 + 1] + W[8 + r] * m->pos[a * 3 + 2] + W[12 + r];
        B[r] = W[r] * m->pos[b * 3] + W[4 + r] * m->pos[b * 3 + 1] + W[8 + r] * m->pos[b * 3 + 2] + W[12 + r];
      }
      lite3d_seg(l, vp, A, B, pw, ph, kind);
    }
}
static void lite3d_overlay(Lite3D *l, const Mesh3D *base, const Mesh3D *m, const float vp[16], int pw, int ph) {
  l->nsegs = 0;
  unsigned ov = l->req.overlay;
  if (!ov || !m) return;
  float r = SDL_max(m->bmax[0] - m->bmin[0], SDL_max(m->bmax[1] - m->bmin[1], m->bmax[2] - m->bmin[2]));
  if (ov & 2) for (int q = 0; q + 2 < m->ni && l->nsegs < 400000; q += 3)   // (the triangles' edges)
    for (int e = 0; e < 3; e++) {
      unsigned a = m->idx[q + e], b = m->idx[q + (e + 1) % 3];
      if (a < (unsigned)m->nv && b < (unsigned)m->nv) lite3d_seg(l, vp, &m->pos[a * 3], &m->pos[b * 3], pw, ph, 0);   // (a shared edge: twice)
    }
  if (ov & 4) for (int v = 0; v < m->nv && l->nsegs < 400000; v++) {   // (a vertex's normal, 3% of its size)
    const float *P = &m->pos[v * 3], *N = &m->nrm[v * 3];
    float b[3] = { P[0] + N[0] * r * 0.03f, P[1] + N[1] * r * 0.03f, P[2] + N[2] * r * 0.03f };
    lite3d_seg(l, vp, P, b, pw, ph, 1);
  }
  if ((ov & 1) && base->njoints) {                 // (the joints as they're posed: a bone to each one's parent)
    float *W = SDL_malloc(sizeof(float) * 16 * (size_t)base->njoints), *mats = SDL_malloc(sizeof(float) * 16 * (size_t)SDL_max(base->nbinds, 1));
    if (l->req.bclip > 0 && l->req.bw > 0) { pose_blend.clip = l->req.bclip - 1; pose_blend.t = l->req.bt; pose_blend.w = SDL_min(l->req.bw, 1); pose_blend.loop = l->req.loop; }
    bool posed_ok = W && mats && mesh3d_pose(base, l->req.clip - 1, l->req.t, l->req.loop, mats, W);
    pose_blend.w = 0;
    if (posed_ok) {
      for (int j = 0; j < base->njoints; j++) {
        const float *J = &W[j * 16];
        int p = base->joints[j].parent;
        if (p >= 0) lite3d_seg(l, vp, &W[p * 16 + 12], &J[12], pw, ph, 2);
        lite3d_seg(l, vp, &J[12], &J[12], pw, ph, 3);
      }
    }
    SDL_free(W); SDL_free(mats);
  }
}
static void lite3d_request(const EditorView3D *v) {
  Lite3D *l = NULL, *free_one = NULL;
  for (int i = 0; i < (int)SDL_arraysize(lite3d); i++) {
    if (lite3d[i].used && !strcmp(lite3d[i].req.key, v->key)) l = &lite3d[i];
    else if (!lite3d[i].used && !free_one) free_one = &lite3d[i];
  }
  if (v->remove) { if (l) lite3d_free(l); return; }
  if (!l) { if (!free_one) return; l = free_one; l->used = true; }
  l->req = *v;
}
static bool lite3d_info(const char *file, EditorModelInfo *out) {
  if (!g_mesh3d_viewer) { SDL_strlcpy(out->err, "no viewer yet", sizeof out->err); return false; }
  char name[1100];
  SDL_snprintf(name, sizeof name, "file:%s", file);
  Mesh3D *m = mesh3d_get_ex(g_mesh3d_viewer, name, true);   // (now, or waited for: asked for its answer)
  if (!m) {
    for (int i = 0; i < nmeshes3d; i++) if (!strcmp(meshes3d[i].file, file)) SDL_strlcpy(out->err, meshes3d[i].err, sizeof out->err);
    if (!out->err[0]) SDL_strlcpy(out->err, "can't read it", sizeof out->err);
    return false;
  }
  out->nv = m->nv; out->ni = m->ni; out->nparts = SDL_min(m->nparts, 32); out->ntex = SDL_min(m->ntex, 32);
  out->njoints = m->njoints; out->nclips = SDL_min(m->nclips, 32);
  for (int i = 0; i < out->nclips; i++) { SDL_strlcpy(out->clip_name[i], m->clips[i].name, sizeof out->clip_name[i]); out->clip_len[i] = m->clips[i].duration; out->clip_loops[i] = m->clips[i].loops; }
  out->nmorphs = SDL_min(m->nmorphs, 32);
  for (int i = 0; i < out->nmorphs; i++) SDL_strlcpy(out->morph_name[i], m->morphs[i].name, sizeof out->morph_name[i]);
  SDL_memcpy(out->bmin, m->bmin, sizeof out->bmin); SDL_memcpy(out->bmax, m->bmax, sizeof out->bmax);
  for (int i = 0; i < out->nparts; i++) { SDL_memcpy(out->parts[i].base, m->parts[i].base, 16); out->parts[i].tex = m->parts[i].tex; out->parts[i].tris = m->parts[i].count / 3; }
  for (int i = 0; i < out->ntex; i++) { out->tex_w[i] = m->tex[i].w; out->tex_h[i] = m->tex[i].h; }
  return true;
}
// every lite view, under lite's picture: dst in window points (lite's pixels / retina), clipped to `clip`
static void lite3d_draw(Viewer *V, SDL_FRect clip, float retina) {
  g_mesh3d_viewer = V;
  for (int i = 0; i < (int)SDL_arraysize(lite3d); i++) {
    Lite3D *l = &lite3d[i];
    if (!l->used || l->req.w < 2 || l->req.h < 2) continue;
    int pw = (int)l->req.w, ph = (int)l->req.h;
    if (pw > 4096 || ph > 4096) continue;
    char name[1100];
    SDL_snprintf(name, sizeof name, "file:%s", l->req.file);
    Mesh3D *m = l->req.file[0] ? mesh3d_get(V, name) : NULL;
    unsigned mver = m ? m->version + 1 : 0;   // (a ground: the built-in plane, never read again)
    Cam3D *cam = &l->cam;
    bool gpu = g3_init();
    bool again = !l->drawn || memcmp(&l->req, &l->last, sizeof l->req) || mver != l->mver || gpu != cam->gpu;
    if (again) {
      cam->gpu = gpu && g3_view_size(&cam->g, V->ren, pw, ph);
      if (!cam->gpu && !r3_begin(&cam->t, pw, ph, l->req.clear)) continue;
      float view[16], proj[16], vp[16], I[16];
      m4_look_at(l->req.eye, l->req.at, l->req.up, view);
      g3_cam_set(l->req.eye, view);
      SDL_zero(g3_lod);                            // (the editor's views: their own (the benchmark's), not a game's)
      m4_perspective(l->req.fov, (float)pw / ph, l->req.znear > 0 ? l->req.znear : 0.01f, l->req.zfar > 0 ? l->req.zfar : 1000, proj);
      Uint64 t0 = SDL_GetTicksNS();
      m4_mul(proj, view, vp);
      m4_identity(I);
      R3Light Lt;
      SDL_zero(Lt);
      SDL_memcpy(Lt.ambient, l->req.ambient, 12); SDL_memcpy(Lt.sun_dir, l->req.sun_dir, 12); SDL_memcpy(Lt.sun_col, l->req.sun_col, 12);
      v3_norm(Lt.sun_dir);
      static const float white[4] = { 1, 1, 1, 1 };
      cam->g.n = 0;
      if (m && (m->njoints || m->nmorphs) && (l->req.clip > 0 || l->req.morph_mask)) {   // (a clip at t, the panel's blend shapes: posed)
        char pk[100];
        SDL_snprintf(pk, sizeof pk, "lite:%s", l->req.key);
        float set[256];
        for (int k = 0; k < 256; k++) set[k] = k < 32 && (l->req.morph_mask >> k & 1) ? l->req.morph[k] : NAN;
        if (l->req.bclip > 0 && l->req.bw > 0) { pose_blend.clip = l->req.bclip - 1; pose_blend.t = l->req.bt; pose_blend.w = SDL_min(l->req.bw, 1); pose_blend.loop = l->req.loop; }
        Mesh3D *posed = pose3d_get(pk, m, l->req.clip - 1, l->req.t, l->req.loop, l->req.morph_mask ? set : NULL);
        pose_blend.w = 0;
        if (posed) m = posed;
      }
      if (m && !l->req.hide_model) { G3Item *gi = g3_add(&cam->g, m, I, white, NULL); if (gi) gi->outline = l->req.outline; }   // (M: off, its bones alone, say; O: its outline)
      int side = 1;
      float wire_d[6], wire_W[6][16], prev_d[6], prev_W[6][16]; int wire_k[6]; const Mesh3D *wire_m[6] = { 0 }, *prev_m[6] = { 0 };   // (Wireframe: one copy at each level drawn so too:
                                                   //  the nearest by its place on the grid (not its root bone: no flicker), the last one kept till another is 5% nearer)
      if (m && !l->req.hide_model && l->req.copies > 1) {   // the benchmark: copies on a grid round it, rings outwards; each its clip from its own time
        const Mesh3D *b0 = l->req.file[0] ? mesh3d_get(V, name) : m;
        float sp = SDL_max(b0->bmax[0] - b0->bmin[0], b0->bmax[2] - b0->bmin[2]) * 1.6f + 1e-3f;
        Mesh3D *base = l->req.file[0] ? mesh3d_get(V, name) : NULL;
        bool anim = base && base->njoints && l->req.clip > 0 && l->req.clip <= base->nclips;
        float dur = anim ? SDL_max(base->clips[l->req.clip - 1].duration, 1e-3f) : 0;
        int n = l->req.copies - 1;
        float rad = 0.5f * sqrtf((b0->bmax[0] - b0->bmin[0]) * (b0->bmax[0] - b0->bmin[0]) + (b0->bmax[1] - b0->bmin[1]) * (b0->bmax[1] - b0->bmin[1]) + (b0->bmax[2] - b0->bmin[2]) * (b0->bmax[2] - b0->bmin[2]));
        float LD[5] = { rad * 5, rad * 10, rad * 20 };   // (where each level begins: the panel's, else 5, 10, 20 radii away)
        int nl = 3;
        if (l->req.lod_n > 0) { nl = SDL_min(l->req.lod_n, 4); SDL_memcpy(LD, l->req.lod_d, sizeof(float) * (size_t)nl); }
        while (side * side < l->req.copies) side += 2;
        for (int q = 0; q < 6; q++) { wire_d[q] = -1; wire_k[q] = -1; wire_m[q] = NULL; prev_d[q] = -1; }
        for (int ring = 1, k = 0; k < n && ring <= side; ring++)
          for (int gz = -ring; gz <= ring && k < n; gz++) for (int gx = -ring; gx <= ring && k < n; gx++) {
            if (SDL_max(SDL_abs(gx), SDL_abs(gz)) != ring) continue;
            float W[16];
            m4_trs(gx * sp, 0, gz * sp, 0, 0, 0, 1, 1, 1, W);
            Mesh3D *cm = base ? base : m;
            int lv = 0;
            if (l->req.lod) {                      // (its level: by its distance from the camera)
              float dx = gx * sp - l->req.eye[0], dy = -l->req.eye[1], dz = gz * sp - l->req.eye[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
              for (int q = 0; q < nl; q++) if (d > LD[q]) lv = q + 1;
              cm = mesh3d_lod(cm, lv);
              if (lv > 0 && (wire_d[lv] < 0 || d < wire_d[lv])) { wire_d[lv] = d; wire_k[lv] = k; }   // (the nearest at each level: its wireframe)
              if (lv > 0 && l->wire_prev[lv] == k + 1) prev_d[lv] = d;
            }
            if (anim) {                            // (64 poses at most, shared round: each from its own time, skinned on the GPU)
              char pk[100];
              int ph = k % (l->req.lod ? 32 : 64);   // (with levels: a pose a level each, 32 x 4 kept)
              SDL_snprintf(pk, sizeof pk, "lite:%s:%d:%d", l->req.key, ph, lv);
              float off = (float)((ph * 2654435761u) % 1000u) / 1000.f * dur;
              pose3d_gpu = cam->gpu && G3.skin_pipe;
              Mesh3D *pc = pose3d_get(pk, cm, l->req.clip - 1, l->req.t + off, true, NULL);
              pose3d_gpu = false;
              if (pc) cm = pc;
            }
            float lt[4] = { 1, 1, 1, 1 };          // (Tint the levels: each its colour, painted over the texture's grey (alpha 2 + 1: the
            if (l->req.lod_tint && lv > 0) {       //  GPU's mesh.vert), else multiplied (the CPU's))
              const float *c = l->req.lod_n > 0 ? l->req.lod_col[lv - 1] : (const float[3]){ 0.4f, 1, 0.4f };
              lt[0] = c[0]; lt[1] = c[1]; lt[2] = c[2]; lt[3] = cam->gpu ? 3 : 1;
            }
            G3Item *ci = g3_add(&cam->g, cm, W, lt, NULL);
            if (ci && l->req.lod && (anim ? cm->gpu_mats != NULL : true)) {   // (its shadow: a level simpler, as a game's lod.shadow = 1)
              const Mesh3D *sm = mesh3d_lod(base ? base : m, lv + 1);
              if (sm != (anim ? cm->gpu_base : cm) && sm != (base ? base : m)) ci->shadow_m = sm;
            }
            if (lv > 0 && wire_k[lv] == k) { wire_m[lv] = cm; SDL_memcpy(wire_W[lv], W, sizeof W); }
            if (lv > 0 && l->wire_prev[lv] == k + 1) { prev_m[lv] = cm; SDL_memcpy(prev_W[lv], W, sizeof W); }
            k++;
          }
      }
      lite3d_overlay(l, l->req.file[0] ? mesh3d_get(V, name) : NULL, m, vp, pw, ph);
      if ((l->req.overlay & 2) && l->req.copies > 1 && l->req.lod)   // (and the nearest copy at each level: its own, simpler, in its colour)
        for (int q = 1; q < 6; q++) {
          if (prev_m[q] && prev_d[q] >= 0 && prev_d[q] <= wire_d[q] * 1.05f) { wire_m[q] = prev_m[q]; SDL_memcpy(wire_W[q], prev_W[q], sizeof wire_W[q]); }
          else l->wire_prev[q] = wire_m[q] ? wire_k[q] + 1 : 0;
          if (wire_m[q]) lite3d_wire(l, wire_m[q], wire_W[q], vp, pw, ph, (unsigned char)(10 + q));
        }
      Mesh3D *ground = m && l->req.ground ? mesh3d_get(V, "plane") : NULL;
      const Mesh3D *gb = l->req.file[0] ? mesh3d_get(V, name) : NULL;   // (the floor: where the model stands as read, not as posed,
      if (!gb) gb = m;                             //  else it moves and grows with the clip)
      if (ground) {                                // (a floor under it: what its shadow falls on)
        float r = SDL_max(gb->bmax[0] - gb->bmin[0], SDL_max(gb->bmax[1] - gb->bmin[1], gb->bmax[2] - gb->bmin[2])), G[16];
        float gc[4] = { 0.55f, 0.57f, 0.6f, 1 };
        float gs = r * 4 * side;                   // (the benchmark's copies stand on it too)
        m4_trs((gb->bmin[0] + gb->bmax[0]) / 2, gb->bmin[1] - r * 0.002f, (gb->bmin[2] + gb->bmax[2]) / 2, 0, 0, 0, gs, 1, gs, G);
        g3_add(&cam->g, ground, G, gc, NULL);
      }
      if (l->req.land_h) {                         // a landscape (plugins/landscape's preview): its mesh, at the middle
        char lk[64];
        SDL_snprintf(lk, sizeof lk, "lite:%s", l->req.key);
        Mesh3D *lm = land3d_get(lk, l->req.land_ver, l->req.land_nx, l->req.land_nz, l->req.land_w, l->req.land_d, l->req.land_h, l->req.land_c);
        if (lm) g3_add(&cam->g, lm, I, white, NULL);
      }
      if (l->req.fol_n && l->req.fol) {            // a scatter's copies (plugins/foliage's preview), instanced; its floor
        if (l->req.ground && l->req.fol_w > 0) {
          float G[16], gc[4] = { 0.36f, 0.45f, 0.27f, 1 };
          m4_trs(0, -0.002f, 0, 0, 0, 0, l->req.fol_w, 1, l->req.fol_d, G);
          g3_add(&cam->g, mesh3d_get(V, "plane"), G, gc, NULL);
        }
        Mesh3D *mm[32] = { 0 };
        for (int k = 0; k < l->req.fol_nmesh && k < 32; k++) mm[k] = l->req.fol_mesh[k][0] ? mesh3d_get(V, l->req.fol_mesh[k]) : NULL;
        for (int i = 0; i < l->req.fol_n; i++) {
          const float *f = &l->req.fol[i * 14];
          int li = (int)f[0] - 1;
          if (li < 0 || li >= 32 || !mm[li]) continue;
          float W[16], tint[4] = { f[10], f[11], f[12], 1 };
          m4_trs(f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], W);
          G3Item *gi = g3_add(&cam->g, mm[li], W, tint, NULL);
          if (gi) { gi->sway = l->req.fol_wind[li]; gi->fade = l->req.fol_fade[li]; }
        }
      }
      l->outlined = outline3d_build(cam, V->ren, &cam->g, vp, pw, ph);
      if (l->req.shadows) { Lt.shadows = true; Lt.shadow_size = 2048; s3_sun_fit(&cam->g, &Lt, l->req.at, 0); }
      l->st[0] = cam->g.n;
      if (cam->gpu) {
        SDL_memcpy(g3_eye, l->req.eye, sizeof g3_eye); g3_time = l->req.time;
        if (!g3_render(&cam->g, l->req.clear, vp, &Lt)) continue;
        cam->read = false;
        l->st[2] = cam->g.tris; l->st[3] = cam->g.draws;
      } else {
        r3_render(&cam->t, &cam->g, vp, &Lt);
        if (!cam->tex || cam->tw != pw || cam->th != ph) {
          if (cam->tex) SDL_DestroyTexture(cam->tex);
          cam->tex = SDL_CreateTexture(V->ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, pw, ph);
          cam->tw = pw; cam->th = ph;
          if (cam->tex) SDL_SetTextureScaleMode(cam->tex, SDL_SCALEMODE_NEAREST);
        }
        if (!cam->tex) continue;
        SDL_UpdateTexture(cam->tex, NULL, cam->t.rgba, pw * 4);
      }
      l->st[1] = cam->g.culled; if (!cam->gpu) { l->st[2] = cam->t.tris; l->st[3] = -1; }
      l->st[4] = (int)((SDL_GetTicksNS() - t0) / 1000);
      l->st[5] = m && m->njoints && cam->gpu ? (G3.skin_pipe ? 1 : 0) : -1;
      l->last = l->req; l->mver = mver; l->drawn = true; l->draws++;
    }
    SDL_Texture *pic = cam->gpu ? cam->g.wrap : cam->tex;
    if (!pic) continue;
    SDL_SetTextureBlendMode(pic, SDL_BLENDMODE_NONE);   // (opaque: kit.gpu's lesson, its clear colour's alpha is not a hole)
    SDL_FRect dst = { l->req.x / retina, l->req.y / retina, l->req.w / retina, l->req.h / retina }, in;
    if (!SDL_GetRectIntersectionFloat(&dst, &clip, &in)) continue;
    SDL_FRect src = { (in.x - dst.x) * retina, (in.y - dst.y) * retina, in.w * retina, in.h * retina };
    SDL_RenderTexture(V->ren, pic, &src, &in);
    if (l->outlined && cam->otex) SDL_RenderTexture(V->ren, cam->otex, &src, &in);   // (its outline: yellow, 2 px)
    if (l->nsegs) {                                // (its overlays, over it: clipped to it)
      SDL_Rect cr = { (int)SDL_floorf(in.x), (int)SDL_floorf(in.y), (int)SDL_ceilf(in.w), (int)SDL_ceilf(in.h) };
      SDL_SetRenderClipRect(V->ren, &cr);
      SDL_SetRenderDrawBlendMode(V->ren, SDL_BLENDMODE_BLEND);
      static const unsigned char col[4][4] = { { 235, 235, 245, 70 }, { 90, 170, 255, 200 }, { 255, 210, 60, 255 }, { 255, 120, 40, 255 } };
      for (int kind = 0; kind < 16; kind++) {      // (10 + n: level n's copy's wireframe, in its colour)
        if (kind >= 4 && kind <= 10) continue;
        if (kind < 4) SDL_SetRenderDrawColor(V->ren, col[kind][0], col[kind][1], col[kind][2], col[kind][3]);
        else {
          const float *c = l->req.lod_n > 0 ? l->req.lod_col[SDL_min(kind - 11, 4)] : (const float[3]){ 0.4f, 1, 0.4f };
          SDL_SetRenderDrawColor(V->ren, (Uint8)(c[0] * 255), (Uint8)(c[1] * 255), (Uint8)(c[2] * 255), 150);
        }
        for (int k = 0; k < l->nsegs; k++) {
          const Seg3D *g = &l->segs[k];
          if (g->kind != kind) continue;
          float x1 = dst.x + g->a[0] / retina, y1 = dst.y + g->a[1] / retina, x2 = dst.x + g->a[2] / retina, y2 = dst.y + g->a[3] / retina;
          if (kind == 3) { SDL_FRect d = { x1 - 2, y1 - 2, 4, 4 }; SDL_RenderFillRect(V->ren, &d); }
          else SDL_RenderLine(V->ren, x1, y1, x2, y2);
        }
      }
      SDL_SetRenderClipRect(V->ren, NULL);
    }
  }
}
// a model's thumbnail (editor.h host_model_thumb: the tree's /assets): the CPU's picture px x px, its background
// clear (alpha 0), seen from the front-right and above, fitted, the rest pose
static bool lite3d_thumb(const char *file, int px, unsigned char *rgba) {
  if (!g_mesh3d_viewer || px < 8 || px > 256) return false;
  char name[1100];
  SDL_snprintf(name, sizeof name, "file:%s", file);
  Mesh3D *m = mesh3d_get_ex(g_mesh3d_viewer, name, true);   // (now, or waited for: asked for its answer)
  if (!m) return false;
  static R3Target T;
  static const unsigned char clear[4] = { 0, 0, 0, 0 };
  if (!r3_begin(&T, px, px, clear)) return false;
  float c[3] = { (m->bmin[0] + m->bmax[0]) / 2, (m->bmin[1] + m->bmax[1]) / 2, (m->bmin[2] + m->bmax[2]) / 2 };
  float dx = m->bmax[0] - m->bmin[0], dy = m->bmax[1] - m->bmin[1], dz = m->bmax[2] - m->bmin[2];
  float r = SDL_max(1e-3f, sqrtf(dx * dx + dy * dy + dz * dz) / 2), d = r / sinf(22.5f * 3.14159265f / 180) * 1.02f;
  float eye[3] = { c[0] + d * cosf(0.35f) * sinf(0.6f), c[1] + d * sinf(0.35f), c[2] + d * cosf(0.35f) * cosf(0.6f) }, up[3] = { 0, 1, 0 };
  float view[16], proj[16], vp[16], I[16];
  m4_look_at(eye, c, up, view);
  m4_perspective(45, 1, d * 0.01f, d * 4, proj);
  m4_mul(proj, view, vp);
  m4_identity(I);
  R3Light Lt;
  SDL_zero(Lt);
  Lt.ambient[0] = Lt.ambient[1] = Lt.ambient[2] = 0.4f;
  Lt.sun_dir[0] = -0.4f; Lt.sun_dir[1] = -1; Lt.sun_dir[2] = -0.3f; v3_norm(Lt.sun_dir);
  Lt.sun_col[0] = Lt.sun_col[1] = Lt.sun_col[2] = 0.8f;
  static const float white[4] = { 1, 1, 1, 1 };
  r3_draw(&T, m, I, vp, white, &Lt, NULL);
  SDL_memcpy(rgba, T.rgba, (size_t)px * px * 4);
  return true;
}
static void lite3d_release(void) { for (int i = 0; i < (int)SDL_arraysize(lite3d); i++) if (lite3d[i].cam.g.col || lite3d[i].cam.g.items) g3_view_free(&lite3d[i].cam.g); }
// a lite view's last picture (editor.h host_view3d_pixel; tests): out = w, h, triangles, r, g, b, a (r -1: no pixel asked), overlay lines
static bool lite3d_pixel(const char *key, int x, int y, int *out) {
  for (int i = 0; i < (int)SDL_arraysize(lite3d); i++) {
    Lite3D *l = &lite3d[i];
    if (!l->used || strcmp(l->req.key, key) || !l->drawn) continue;
    Cam3D *c = &l->cam;
    if (x == -2) {                                 // (host_view3d_stats: what the last drawing drew, no read back)
      out[0] = l->st[0]; out[1] = l->st[1]; out[2] = l->st[2]; out[3] = -2; out[4] = l->st[3]; out[5] = l->st[4]; out[6] = l->req.copies;
      out[7] = l->st[5];
      return true;
    }
    if (c->gpu) {
      if (c->t.w != c->g.w || c->t.h != c->g.h || !c->t.rgba) {
        SDL_free(c->t.rgba); c->t.rgba = SDL_malloc((size_t)c->g.w * c->g.h * 4); c->t.w = c->g.w; c->t.h = c->g.h; l->read = l->draws + 1;
      }
      if (l->read != l->draws || !c->t.rgba) {
        if (!c->t.rgba || !g3_read(&c->g, c->t.rgba)) return false;
        l->read = l->draws;
      }
      c->t.tris = c->g.tris;
    }
    out[0] = c->t.w; out[1] = c->t.h; out[2] = c->t.tris; out[3] = -1; out[7] = l->nsegs; out[8] = 0;
    if (l->outlined && c->orgba) for (int k = 0; k < c->ow * c->oh; k++) if (c->orgba[k * 4 + 3]) out[8]++;   // (its outline's pixels)
    if (x >= 0 && y >= 0 && x < c->t.w && y < c->t.h) {
      const unsigned char *p = &c->t.rgba[((size_t)y * c->t.w + x) * 4];
      for (int k = 0; k < 4; k++) out[3 + k] = p[k];
    }
    return true;
  }
  return false;
}

// host_camera3d(path [, x, y]) -> w, h, triangles drawn [, r, g, b, a at x, y | draw calls (the GPU's; else -1), "gpu" | "cpu", culled] | nil: a viewport's
// last picture (tests; later: picking)
static int l_host_camera3d(lua_State *L) {
  const char *path = luaL_checkstring(L, 1);
  for (int i = 0; i < (int)SDL_arraysize(cams3d); i++) {
    Cam3D *c = &cams3d[i];
    if (strcmp(c->path, path)) continue;
    if (c->gpu) {                                  // (the GPU's picture: read back, as the CPU's would be)
      if (c->t.w != c->g.w || c->t.h != c->g.h || !c->t.rgba) {
        SDL_free(c->t.rgba); SDL_free(c->t.depth); c->t.depth = NULL;
        c->t.rgba = SDL_malloc((size_t)c->g.w * c->g.h * 4); c->t.w = c->g.w; c->t.h = c->g.h; c->read = false;
      }
      if (!c->read) {                              // (once a picture: a test's thousands of pixels, one read back)
        if (!c->t.rgba || !g3_read(&c->g, c->t.rgba)) return 0;
        c->read = true;
      }
      c->t.tris = c->g.tris;
    }
    if (!c->t.rgba) continue;
    bool at = lua_isnumber(L, 2) && lua_isnumber(L, 3);   // (asked before anything is pushed: index 2 is then w)
    int x = at ? (int)lua_tointeger(L, 2) : 0, y = at ? (int)lua_tointeger(L, 3) : 0;
    lua_pushinteger(L, c->t.w); lua_pushinteger(L, c->t.h); lua_pushinteger(L, c->t.tris);
    if (at) {
      if (x < 0 || y < 0 || x >= c->t.w || y >= c->t.h) return 3;
      const unsigned char *p = &c->t.rgba[((size_t)y * c->t.w + x) * 4];
      for (int k = 0; k < 4; k++) lua_pushinteger(L, p[k]);
      return 7;
    }
    lua_pushinteger(L, c->gpu ? c->g.draws : -1);   // (the GPU's draw calls: a mesh drawn many times is one a part)
    lua_pushstring(L, c->gpu ? "gpu" : "cpu");
    lua_pushinteger(L, c->g.culled);               // (items out of its view: not drawn, frustum culling)
    return 6;
  }
  return 0;
}
// host_mesh3d(name) -> vertices, indices, parts, textures, its first texture's w, h | nil, why: a model as read (tests)
// host_render3d() -> "gpu" | "cpu", why: what draws 3D viewports here
static int l_host_render3d(lua_State *L) {
  bool ok = g3_init();
  lua_pushstring(L, ok ? "gpu" : "cpu");
  lua_pushstring(L, ok ? gpu_driver() : G3.err);
  return 2;
}
static int l_host_mesh3d(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  if (!g_mesh3d_viewer) return 0;
  Mesh3D *m = mesh3d_get_ex(g_mesh3d_viewer, name, true);   // (now, or waited for: asked for its answer)
  if (!m) {
    lua_pushnil(L);
    for (int i = 0; i < nmeshes3d; i++) if (SDL_strstr(meshes3d[i].file, name[0] == '/' ? name + 8 : name)) { lua_pushstring(L, meshes3d[i].err); return 2; }
    lua_pushstring(L, "not read");
    return 2;
  }
  lua_pushinteger(L, m->nv); lua_pushinteger(L, m->ni); lua_pushinteger(L, m->nparts); lua_pushinteger(L, m->ntex);
  int tw = 0, th = 0;
  for (int i = 0; i < m->ntex; i++) if (m->tex[i].rgba) { tw = m->tex[i].w; th = m->tex[i].h; break; }
  lua_pushinteger(L, tw); lua_pushinteger(L, th);
  lua_pushinteger(L, m->njoints); lua_pushinteger(L, m->nclips); lua_pushinteger(L, m->nmorphs);
  return 9;
}
// host_outline3d(camera path) -> pixels of its selection's outline (0: none; tests)
static int l_host_outline3d(lua_State *L) {
  const char *path = luaL_checkstring(L, 1);
  for (int i = 0; i < (int)SDL_arraysize(cams3d); i++) {
    Cam3D *c = &cams3d[i];
    if (strcmp(c->path, path) || !c->orgba) continue;
    int n = 0;
    for (int k = 0; k < c->ow * c->oh; k++) if (c->orgba[k * 4 + 3]) n++;
    lua_pushinteger(L, n);
    return 1;
  }
  lua_pushinteger(L, 0);
  return 1;
}
// host_pick3d(camera, u, v) -> path, distance | nil: what a ray through its picture at u, v (0..1) hits (tests)
static int l_host_pick3d(lua_State *L) {
  const char *path = luaL_checkstring(L, 1);
  for (int i = 0; i < (int)SDL_arraysize(cams3d); i++) {
    if (strcmp(cams3d[i].path, path)) continue;
    float t;
    const char *hit = pick3d_ray(&cams3d[i], (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3), &t);
    if (!hit) return 0;
    lua_pushstring(L, hit); lua_pushnumber(L, t);
    return 2;
  }
  return 0;
}
// host_pick(x, y) -> path | nil: what a right-click there picks (window points; tests)
static int l_host_pick(lua_State *L) {
  const Pick *p = pick_at((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2));
  if (!p) return 0;
  lua_pushstring(L, p->path);
  return 1;
}
// host_pose3d(name, clip, t, vertex) -> x, y, z: a skinned model's vertex (1-based) posed at t (tests)
static int l_host_pose3d(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  if (!g_mesh3d_viewer) return 0;
  Mesh3D *m = mesh3d_get_ex(g_mesh3d_viewer, name, true);   // (now, or waited for: asked for its answer)
  if (!m || !(m->njoints || m->nmorphs)) return 0;
  int clip = lua_type(L, 2) == LUA_TNUMBER ? (int)lua_tointeger(L, 2) - 1 : mesh3d_clip(m, lua_tostring(L, 2));
  int v = (int)luaL_checkinteger(L, 4) - 1;
  if (v < 0 || v >= m->nv) return 0;
  float set[256];                                  // (5: { name = weight }: blend shapes over the clip's)
  bool any = false;
  if (lua_istable(L, 5)) {
    for (int k = 0; k < 256; k++) set[k] = NAN;
    lua_pushnil(L);
    while (lua_next(L, 5)) {
      int k = lua_type(L, -2) == LUA_TSTRING ? mesh3d_morph_index(m, lua_tostring(L, -2)) : -1;
      if (k >= 0 && k < 256 && lua_isnumber(L, -1)) { set[k] = (float)lua_tonumber(L, -1); any = true; }
      lua_pop(L, 1);
    }
  }
  if (lua_istable(L, 6)) {                         // (6: { clip, t, w }: a second clip blended over it)
    lua_getfield(L, 6, "clip");
    pose_blend.clip = lua_type(L, -1) == LUA_TNUMBER ? (int)lua_tointeger(L, -1) - 1 : mesh3d_clip(m, lua_tostring(L, -1));
    lua_pop(L, 1);
    lua_getfield(L, 6, "t"); pose_blend.t = (float)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, 6, "w"); pose_blend.w = (float)lua_tonumber(L, -1); lua_pop(L, 1);
    pose_blend.loop = false;
  }
  Mesh3D *p = pose3d_get("hook:host_pose3d", m, clip, (float)luaL_optnumber(L, 3, 0), false, any ? set : NULL);
  pose_blend.w = 0;
  if (!p) return 0;
  for (int k = 0; k < 3; k++) lua_pushnumber(L, p->pos[v * 3 + k]);
  return 3;
}
static void draw_gizmo(Viewer *V, Mat M, const char *name) {
  SDL_FPoint o = xf(M, 0, 0), ax = xf(M, 12, 0), ay = xf(M, 0, 12);
  SDL_SetRenderDrawColor(V->ren, 255, 80, 80, 255);
  SDL_RenderLine(V->ren, o.x, o.y, ax.x, ax.y);
  SDL_SetRenderDrawColor(V->ren, 80, 255, 80, 255);
  SDL_RenderLine(V->ren, o.x, o.y, ay.x, ay.y);
  SDL_SetRenderDrawColor(V->ren, 150, 150, 170, 255);
  SDL_RenderDebugText(V->ren, o.x + 4, o.y + 4, name);
}

// ---------------------------------------------------------------------------
// tree traversal
// ---------------------------------------------------------------------------

// ref: 0 = normal node, 1 = root of a `ref` instance, 2 = inside an instance
// Draw order: layers. A node's `layer` component (a name; else its
// parent's; the root's: "default") puts it, and what's below it, in that
// layer; /data/layers' `order` lists the layers bottom to top (unlisted ones
// after, by name: runtime/boot.lua viewer_layers). One pass a layer, each in
// tree order; with one layer (none set), one pass as before.
static char g_lay_names[16][32];
static int g_nlay, g_lay_pass = -1, g_lay_inh;
static int layer_index(const char *name) {
  for (int i = 0; i < g_nlay; i++) if (!strcmp(g_lay_names[i], name)) return i;
  return g_lay_inh;
}

static void draw_node(Viewer *V, int node, Mat parent, Col pcol, int depth, int ref);
// a 2D node itself, not its children (draw_node: them too; retain2d.h: its kept list) -> false: not drawn (hidden: its
// subtree neither); *Mo, *co, *layo: its place, colour, layer (its children's); *kids3d: its subtree drawn by its 3D view
static bool draw_node_self(Viewer *V, int node, Mat parent, Col pcol, int depth, int ref, Mat *Mo, Col *co, int *layo, bool *kids3d) {
  lua_State *L = V->L;
  if (depth > 64 || !lua_checkstack(L, 16)) return false;
  node = absidx(L, node);
  int top = lua_gettop(L);

  lua_getfield(L, node, "c");
  int c = lua_gettop(L);
  if (!lua_istable(L, c)) { lua_settop(L, top); return false; }
  Uint64 cm = comp_mask_of(L, c);                  // (what it has: only those looked up; c: its store now)
  if ((cm & CM(CM_HIDDEN)) && fbool(L, c, "hidden") && ref != 1) { lua_settop(L, top); return false; }
  int lay = g_lay_inh;                             // its layer: its own, or its parent's
  if (g_nlay > 1 && (cm & CM(CM_LAYER))) {
    lua_getfield(L, c, "layer");
    if (lua_type(L, -1) == LUA_TSTRING) lay = layer_index(lua_tostring(L, -1));
    lua_pop(L, 1);
  }
  bool mine = g_lay_pass < 0 || lay == g_lay_pass; // (this pass draws it, or only goes through it)

  // transform
  Mat M = parent;
  bool has_xf = false;
  if (cm & CM(CM_TRANSFORM)) lua_getfield(L, c, "transform"); else lua_pushnil(L);
  if (!lua_istable(L, -1) && (cm & CM(CM_XFORM))) { lua_pop(L, 1); lua_getfield(L, c, "xform"); }   // (its old name, set by a game's own code)
  if (!lua_istable(L, -1) && (cm & CM(CM_POS))) { lua_pop(L, 1); lua_getfield(L, c, "pos"); }
  Row *tr = row_of(L, -1);                         // (a typed one: its matrix kept till it's written, columns.h)
  if (tr) {
    M = mat_mul(parent, mat_of_row(tr));
    has_xf = true;
  } else if (lua_istable(L, -1)) {
    int t = lua_gettop(L);
    float x = (float)fnum(L, t, "x", 0), y = (float)fnum(L, t, "y", 0);
    float r = (float)fnum(L, t, "r", 0), s = (float)fnum(L, t, "s", 1);
    float sx = (float)fnum(L, t, "sx", s), sy = (float)fnum(L, t, "sy", s);
    float kx = (float)fnum(L, t, "shear", 0), ky = (float)fnum(L, t, "shear_y", 0);   // (shear: the top leans right by that much of the height; shear_y: the right side goes down)
    Mat Lm = { cosf(r) * sx, sinf(r) * sx, -sinf(r) * sy, cosf(r) * sy, x, y };
    if (kx != 0 || ky != 0) {                      // (rotate . scale . shear: x' = x - kx y, y' = y + ky x)
      Mat A = Lm;
      Lm.a = A.a + A.c * ky; Lm.b = A.b + A.d * ky;
      Lm.c = A.c - A.a * kx; Lm.d = A.d - A.b * kx;
    }
    M = mat_mul(parent, Lm);
    has_xf = true;
  }
  lua_pop(L, 1);

  // color
  Col col = pcol;
  if (cm & CM(CM_COLOR)) { lua_getfield(L, c, "color"); col = read_color(L, lua_gettop(L), pcol); lua_pop(L, 1); }

  // visuals
  static const struct { const char *k; void (*fn)(Viewer *, int, Mat, Col); int b; } VIS[] = {
    { "tris", draw_tris, CM_TRIS }, { "rect", draw_rect, CM_RECT }, { "circle", draw_circle, CM_CIRCLE },
    { "tilemap", draw_tilemap, CM_TILEMAP },
    { "lines", draw_lines, CM_LINES }, { "sprite", draw_sprite, CM_SPRITE }, { "image", draw_image, CM_IMAGE }, { "text", draw_text, CM_TEXT },
    { "bullets", draw_bullets, CM_BULLETS }, { "particles", draw_particles, CM_PARTICLES },
  };
  bool drew = false;
  acc_reset();
  for (size_t i = 0; mine && i < sizeof VIS / sizeof VIS[0]; i++) {
    if (!(cm & CM(VIS[i].b))) continue;
    lua_getfield(L, c, VIS[i].k);
    if (!lua_isnil(L, -1)) { VIS[i].fn(V, lua_gettop(L), M, col); drew = true; }
    lua_pop(L, 1);
  }
  bool kids_3d = false;                            // (its subtree all 3D: the 3D view's walk went through it, nothing there for this one)
  if (mine && (cm & CM(CM_CAMERA3D))) {            // a 3D viewport: its subtree's 3D nodes, as its picture
    lua_getfield(L, c, "camera3d");
    if (lua_istable(L, -1)) { g_3d_has2d = g_3d_walked = false; draw_camera3d(V, node, lua_gettop(L), M); drew = true; kids_3d = g_3d_walked && !g_3d_has2d && g_lay_pass < 0; }
    lua_pop(L, 1);
  }
  const char *mypath = NULL;                       // (only when it's wanted: placed, drawn, bounded or an instance)
  if (has_xf || drew || (cm & (CM(CM_BOUNDS) | CM(CM_REF)))) {
    lua_getfield(L, node, "path");
    mypath = lua_tostring(L, -1);                  // stays alive in the node table
    lua_pop(L, 1);
  }
  if (mine && has_xf && ref == 0 && mypath && V->selected[0] && !V->standalone && !strcmp(mypath, V->selected) && g_alpha >= 1.f)
    tg_note_2d(mypath, M);                         // (the selection: the gizmo goes there)
  if (mine && has_xf && ref == 0 && mypath && V->selected[0] && !V->standalone && g_alpha >= 1.f && is_selected(V, mypath))
    tg_note_sel2(M);                               // (every one selected: their centre, Center's)
  if (drew && mypath)
    pick_add(mypath, ref ? cur_via : NULL, ref ? cur_cls : NULL, acc_x0, acc_y0, acc_x1, acc_y1,
             acc_solid, acc_seg0, nsegs, 0, 0);

  // bounds: an explicit picking shape in node space
  if (cm & CM(CM_BOUNDS)) lua_getfield(L, c, "bounds"); else lua_pushnil(L);
  if (mine && lua_istable(L, -1) && mypath) {
    int b = lua_gettop(L);
    SDL_FPoint q[32];
    int n = 0;
    float r = (float)fnum(L, b, "r", 0);
    if (r > 0) {                                    // circle
      float cx = (float)fnum(L, b, "x", 0), cy = (float)fnum(L, b, "y", 0);
      for (n = 0; n < 32; n++) {
        float a = n / 32.f * 6.2831853f;
        q[n] = xf(M, cx + r * cosf(a), cy + r * sinf(a));
      }
    } else {                                        // box
      float bw = (float)fnum(L, b, "w", 0), bh = (float)fnum(L, b, "h", 0);
      float bx = (float)fnum(L, b, "x", -bw / 2), by = (float)fnum(L, b, "y", -bh / 2);
      if (bw > 0 && bh > 0) {
        q[0] = xf(M, bx, by); q[1] = xf(M, bx + bw, by);
        q[2] = xf(M, bx + bw, by + bh); q[3] = xf(M, bx, by + bh);
        n = 4;
      }
    }
    if (n) {
      float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
      for (int i = 0; i < n; i++) {
        if (q[i].x < x0) x0 = q[i].x;
        if (q[i].y < y0) y0 = q[i].y;
        if (q[i].x > x1) x1 = q[i].x;
        if (q[i].y > y1) y1 = q[i].y;
      }
      if (fbool(L, b, "aabb")) {                    // screen-aligned box around it
        q[0].x = x0; q[0].y = y0; q[1].x = x1; q[1].y = y0;
        q[2].x = x1; q[2].y = y1; q[3].x = x0; q[3].y = y1;
        n = 4;
      }
      int p0 = npolys;
      acc_poly(q, n);
      pick_add(mypath, ref ? cur_via : NULL, ref ? cur_cls : NULL, x0 + 2, y0 + 2, x1 - 2, y1 - 2,
               false, 0, 0, p0, npolys);
      if (npicks && picks[npicks - 1].poly0 == p0) picks[npicks - 1].bounded = true;
    }
  }
  lua_pop(L, 1);

  // ref: instance another node (and its subtree) with our transform
  if (cm & CM(CM_REF)) lua_getfield(L, c, "ref"); else lua_pushnil(L);
  if (lua_type(L, -1) == LUA_TSTRING) {
    const char *path = lua_tostring(L, -1);
    if (world_call(V, "node", 0, path) && lua_istable(L, -1)) {
      char saved[256], saved_cls[256];
      SDL_strlcpy(saved, cur_via, sizeof saved);
      SDL_strlcpy(saved_cls, cur_cls, sizeof saved_cls);
      if (ref == 0 && mypath) {                     // outermost instance and its class
        SDL_strlcpy(cur_via, mypath, sizeof cur_via);
        SDL_strlcpy(cur_cls, path, sizeof cur_cls);
      }
      int inh = g_lay_inh;
      g_lay_inh = lay;
      draw_node(V, -1, M, col, depth + 1, 1);
      g_lay_inh = inh;
      SDL_strlcpy(cur_via, saved, sizeof cur_via);
      SDL_strlcpy(cur_cls, saved_cls, sizeof cur_cls);
      drew = true;
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
  if (drew) V->drawn++;

  // gizmos (dev UI only): placed nodes with nothing to draw; with the toolbar's
  // Gizmos on, the selected nodes and everything under them too (/: all)
  if (mine && has_xf && ref == 0 && !V->standalone && ((V->gizmos && gizmo_wanted(V, mypath)) || !drew) && g_alpha >= 1.f) {   // (not a ghost's)
    lua_getfield(L, node, "name");
    draw_gizmo(V, M, lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
    lua_pop(L, 1);
    if (!drew && mypath) {                          // markers are clickable too
      SDL_FPoint o = xf(M, 0, 0);
      pick_add(mypath, NULL, NULL, o.x - 6, o.y - 6, o.x + 14, o.y + 14, true, 0, 0, 0, 0);
    }
  }

  *Mo = M; *co = col; *layo = lay; *kids3d = kids_3d;
  lua_settop(L, top);
  return true;
}
static bool g_retain2 = true;                      // (REPLAY_RETAIN=0: walked every frame, as before)
static double g_walk2d_ms[2];                      // (--prof: the 2D walk's time: [0] walked, [1] from the kept list)
#include "retain2d.h"                              // (the 2D walk's list kept: the nodes that didn't change, from C alone)
// a 2D node and its subtree (the 2D walk; the kept list made as it goes: retain2d.h)
static void draw_node(Viewer *V, int node, Mat parent, Col pcol, int depth, int ref) {
  lua_State *L = V->L;
  if (depth > 64 || !lua_checkstack(L, 16)) return;
  node = absidx(L, node);
  int top = lua_gettop(L);
  int ei = ref == 0 ? ret2_record(V, node, depth) : -1;   // (recording: its entry; -1 not)
  Mat M; Col col; int lay; bool kids_3d;
  if (!draw_node_self(V, node, parent, pcol, depth, ref, &M, &col, &lay, &kids_3d)) { ret2_nokids(ei); return; }
  // children, in sorted order (in our layer, unless they say otherwise)
  if (kids_3d) { ret2_nokids(ei); lua_settop(L, top); return; }   // (a 3D view's subtree with nothing 2D: drawn by its walk, not walked again)
  int inh = g_lay_inh;
  g_lay_inh = lay;
  if (depth > 0) lua_getfield(L, node, "_kids");   // (below the root: its sorted children as the root's w:children made them
  if (depth == 0 || !lua_istable(L, -1)) { if (depth > 0) lua_pop(L, 1); world_call(V, "children", node, NULL); }   // this frame)
  if (lua_istable(L, -1)) {
    int kids = lua_gettop(L), n = (int)objlen(L, kids);
    for (int i = 1; i <= n; i++) {
      lua_rawgeti(L, kids, i);
      bool live = true;                            // the root's children: only /o and /e are drawn (the layout; ecs: World:live)
      if (depth == 0 && ref == 0) {
        lua_getfield(L, -1, "path");
        const char *cp = lua_tostring(L, -1);
        if (cp && world_call(V, "live", 0, cp)) live = lua_toboolean(L, -1);
        lua_pop(L, 2);
      }
      if (live) draw_node(V, -1, M, col, depth + 1, ref ? 2 : 0);
      else if (ref == 0) ret2_dead(V, -1, depth + 1);   // (not drawn: an entry that says so, its subtree not in the list)
      lua_pop(L, 1);
    }
  }
  g_lay_inh = inh;
  lua_settop(L, top);
}

// a world's tree, from its root (on the stack at `node`): one pass a layer
static void draw_layers(Viewer *V, int node, Mat cam, Col col) {
  lua_State *L = V->L;
  g_cam2d = cam;                                   // (particles: their world to the screen)
  node = absidx(L, node);
  g_nlay = 0;
  int def = 0;
  lua_getglobal(L, "viewer_layers");               // the layers' names, bottom to top
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  if (lua_pcall(L, 1, 1, 0) == 0 && lua_istable(L, -1)) {
    int n = (int)objlen(L, -1);
    for (int i = 1; i <= n && g_nlay < 16; i++) {
      lua_rawgeti(L, -1, i);
      if (lua_isstring(L, -1)) {
        SDL_strlcpy(g_lay_names[g_nlay], lua_tostring(L, -1), sizeof g_lay_names[0]);
        if (!strcmp(g_lay_names[g_nlay], "default")) def = g_nlay;
        g_nlay++;
      }
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  g_lay_inh = def;
  if (g_nlay <= 1) { g_lay_pass = -1; ret2_walk(V, node, cam, col); return; }   // (from its kept list when it can: retain2d.h)
  for (int p = 0; p < g_nlay; p++) { g_lay_pass = p; g_lay_inh = def; draw_node(V, node, cam, col, 0, 0); }
  g_lay_pass = -1;
}
